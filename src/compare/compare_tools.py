# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Compare the results of two versions of csa-complexity on the same code, and show everything that changed.

Usage: compare_tools.py [options] base new file-or-directory... [-- compiler flags]. `base` and `new` are the two tools.
Of a directory, all .cpp files below it are analyzed. For two versions of the analyzed code, there is compare.py.

A file with lines `// OPTION: <name>=<value>`, as in tests/cases, is analyzed twice: without and with these options.

A changed result is not an error, because only a reviewer can tell whether it is right. Exit status: 0 if the comparison
ran; 1 if the new tool crashes, fails or exceeds the time limit on an input on which the base does not (a base that only
fails does not excuse a crash or the time limit); 2 if nothing was compared, or this script is used wrongly.

Results are matched by function, line, parameters and file. If several are the same in all of that, such as instances of
a template, they are matched by position. If their number changed, equal results are matched first, and the others by
position. What is left has disappeared or is new.
"""

import argparse
import json
import os
import re
import signal
import subprocess
import sys
import time
import traceback
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, field
from itertools import takewhile
from pathlib import Path, PurePath
from typing import TYPE_CHECKING, Any

if TYPE_CHECKING:
    from collections.abc import Iterable

KEY = ("function", "line", "parameters", "file")
SHOWN = ("class", "big_o", "incomplete", "not_counted")  # in every row
NEEDED = {*KEY, *SHOWN, "recursive", "unknown", "terms", "all_code_analyzed"}

SLOWER, SLOWER_SECONDS = 2, 0.5  # much slower: more than this many times, and by more than this
CERTAIN_SECONDS = 5  # by more than this: slower without measuring it again

# A step can add 1 MiB to the job summary of GitHub. If it adds more, the summary is not shown, and the job stays green
SUMMARY_BYTES = 1_000_000
FEW = 10  # how many names a row of the summary has
LONG = 160  # characters that the summary shows of one text


# a result as a tool printed it. Any: the fields are compared as they come, and the two tools can print different ones
type Entry = dict[str, Any]


class NotComparedError(Exception):
    pass


# --- running the tools


@dataclass(frozen=True)
class Input:
    label: str
    arguments: tuple[str, ...]


@dataclass
class Run:
    seconds: float
    problem: str | None = None  # why there is no result
    entries: list[Entry] = field(default_factory=list)
    killed: bool = False  # the problem is a crash or the time limit
    messages: list[str] = field(
        default_factory=list
    )  # such as compile errors, because of which functions can be missing


def run_tool(tool: str, item: Input, limit: float) -> Run:
    start = time.monotonic()
    try:
        done = subprocess.run(
            [tool, "--json", "--hide-diagnostics", *item.arguments],
            stdin=subprocess.DEVNULL,
            capture_output=True,
            encoding="utf-8",
            errors="replace",
            timeout=limit,
            check=False,
        )
    except subprocess.TimeoutExpired:
        return Run(time.monotonic() - start, f"exceeds the time limit of {limit:g} s", killed=True)
    seconds = time.monotonic() - start
    said = [line.strip() for line in done.stderr.splitlines() if line.strip()]
    if done.returncode < 0:
        try:
            name = signal.Signals(-done.returncode).name
        except ValueError:
            name = f"signal {-done.returncode}"
        return Run(seconds, ": ".join([f"crashes with {name}", *said[:1]]), killed=True)
    if done.returncode > 0:
        return Run(seconds, ": ".join([f"fails with exit status {done.returncode}", *said[:1]]))
    try:
        entries = json.loads(done.stdout)
        missing = set().union(*(NEEDED - entry.keys() for entry in entries))
    except (ValueError, TypeError, AttributeError) as error:
        return Run(seconds, f"prints something else than results: {error}")
    if missing:
        return Run(seconds, f"prints results without {', '.join(sorted(missing))}")
    here = f"{Path.cwd()}{os.sep}"
    name = "csa-complexity: "
    messages = [line.removeprefix(name).replace(here, "") for line in said if line.startswith(name)]
    if not all(entry["all_code_analyzed"] for entry in entries):
        messages.append("not all code is analyzed")
    return Run(seconds, entries=entries, messages=messages)


def is_slower(base: Run, new: Run, seconds: float = SLOWER_SECONDS) -> bool:
    return new.seconds > SLOWER * base.seconds and new.seconds - base.seconds > seconds


def run_both(base: str, new: str, items: list[Input], jobs: int, limit: float) -> list[tuple[Run, Run]]:
    """(base run, new run) for each input"""

    def run_pair(item: Input) -> tuple[Run, Run]:
        return run_tool(base, item, limit), run_tool(new, item, limit)

    with ThreadPoolExecutor(jobs) as pool:
        pairs = list(pool.map(run_pair, items))
    # What runs at the same time can make each of them look slow. In the base, that hides that the new one is. So
    # measure everything again, with nothing next to it, except what cannot be much slower or is so without a doubt
    for item, (old_run, new_run) in zip(items, pairs, strict=True):
        if old_run.problem or new_run.problem or new_run.seconds <= SLOWER_SECONDS:
            continue
        if is_slower(old_run, new_run, CERTAIN_SECONDS):
            continue
        for run, tool in (old_run, base), (new_run, new):
            again = run_tool(tool, item, limit)
            if not again.problem:
                run.seconds = min(run.seconds, again.seconds)
            elif run is new_run:  # it does not always crash
                run.problem, run.killed = again.problem, again.killed
    return pairs


def inputs(paths: Iterable[str], flags: list[str], options: list[str]) -> list[Input]:
    files = []
    for path in map(Path, paths):
        if path.is_dir():
            found = sorted(p for p in path.rglob("*.cpp") if p.is_file())
            if not found:
                raise NotComparedError(f"{path} has no .cpp files")
            files += found
        elif path.is_file():
            files.append(path)
        else:
            raise NotComparedError(f"{path} does not exist")
    result = []
    for path in files:
        file = os.path.abspath(path)  # noqa: PTH100 - pathlib keeps ".." or follows links
        result.append(Input(str(path), (*options, file, *flags)))
        text = path.read_text(encoding="utf-8", errors="replace")
        own = re.findall(r"^// OPTION: (partitioned|bound|path-filter)=(.+?)\s*$", text, re.MULTILINE)
        others = re.findall(r"^// OPTION: source=(\S+)\s*$", text, re.MULTILINE)
        if own or others:
            own = [f"--{name}={value}" for name, value in own]
            # as written: pathlib would drop a "./" or a trailing "/" of a source
            others = [os.path.join(Path(file).parent, other) for other in others]  # noqa: PTH118
            result.append(Input(f"{path} (with its options)", (*options, *own, file, *others, *flags)))
    return result


# --- comparing


def matched(old: list[Entry], new: list[Entry]) -> list[tuple[Entry | None, Entry | None, tuple[int, int]]]:
    """(old entry or None, new entry or None, how many old and new entries have this key) for each result"""
    before, after = defaultdict(list), defaultdict(list)
    for groups, entries in (before, old), (after, new):
        for entry in entries:
            groups[tuple(entry[k] for k in KEY)].append(entry)
    result = []
    for key in before | after:
        a, b = before[key], after[key]
        counts = len(a), len(b)
        if len(a) != len(b):
            left = []
            for entry in b:
                if (same := next((i for i, other in enumerate(a) if not difference(other, entry)), None)) is None:
                    left.append(entry)
                else:
                    result.append((a.pop(same), entry, counts))
            b = left
        both = min(len(a), len(b))
        result += [(x, y, counts) for x, y in zip(a, b, strict=False)]
        result += [(x, None, counts) for x in a[both:]] + [(None, y, counts) for y in b[both:]]
    return result


def signs(entry: Entry) -> Counter[str | tuple[str, str | None]]:
    """What says that the result can be too low, and how often"""
    found = Counter(entry["not_counted"]) + Counter(entry["unknown"]) + Counter(["(recursion)"] * entry["recursive"])
    for term in entry["terms"]:
        for factor in term:
            if factor["kind"] in ("unknown", "iterations", "depth"):
                found[factor["symbol"], factor["place"]] += factor["exponent"]
    return found


def is_lower(old: Entry, new: Entry) -> bool:
    def exponents(entry: Entry) -> list[dict[tuple[str, str | None, bool], int]]:
        return [{(f["symbol"], f["place"], f["log"]): f["exponent"] for f in term} for term in entry["terms"]]

    def degree(entry: Entry) -> tuple[int, int]:  # how many sizes are multiplied, and then how many logarithms
        return max(
            (sum(n for (*_, log), n in t.items() if not log), sum(n for (*_, log), n in t.items() if log))
            for t in exponents(entry)
        )

    def covers(entry: Entry, other: Entry) -> bool:
        return all(
            any(all(t.get(f, 0) >= n for f, n in term.items()) for t in exponents(entry)) for term in exponents(other)
        )

    return degree(new) < degree(old) or (covers(old, new) and not covers(new, old))


@dataclass
class Row:
    label: str
    where: list[str]
    old: list[tuple[str, str]]
    new: list[tuple[str, str]]


@dataclass
class Section:
    title: str
    rows: list[Row] = field(default_factory=list)
    folded: bool = False

    def count(self) -> int:
        return sum(len(row.where) for row in self.rows)


@dataclass
class Report:
    intro: list[str]
    sections: list[Section]
    failures: int  # inputs on which only the new tool fails


def difference(old: Entry, new: Entry) -> list[str]:
    """The fields that both have, and that differ"""
    return [f for f in old if f in new and f not in KEY and f != "all_code_analyzed" and old[f] != new[f]]


def describe(entry: Entry | None, other: Entry | None) -> list[tuple[str, str]]:
    """The lines for one entry: (text, the same text of the other one)"""
    if entry is None:
        return [("no result", "")]

    def texts(e: Entry | None) -> dict[str, str]:
        if e is None:
            return defaultdict(str)
        result = {f: str(e[f]) if isinstance(e[f], str) else json.dumps(e[f], ensure_ascii=False) for f in e}
        result["class"] = f"{'at least ' if e['incomplete'] else ''}{e['class']}"
        result["incomplete"] = "incomplete" if e["incomplete"] else "complete"
        return result

    mine, others = texts(entry), texts(other)
    # first the names that only this one has
    theirs = other["not_counted"] if other else []
    names = sorted(entry["not_counted"], key=lambda name: name in theirs)
    lines = [(mine[f], others[f]) for f in ("class", "big_o", "incomplete")]
    if names:
        lines.append((f"not counted ({len(names)}): {', '.join(names)}", ""))
    changed = difference(entry, other) if other else []
    if set(changed) & set(SHOWN):  # otherwise both sides would look the same without the other fields
        changed = [f for f in changed if f in ("recursive", "unknown")]
    lines += [(f"{f}: {mine[f]}", f"{f}: {others[f]}") for f in changed if f not in SHOWN]
    return lines


def compare(tools: list[str], items: list[Input], jobs: int, limit: float) -> Report:
    pairs = run_both(*tools, items, jobs, limit)
    failed = Section("Crashes, time limits and errors")
    gone = Section("Results that disappeared")
    complete = Section("Results that changed and are complete now")
    lost = Section("Results that lost an unknown, or something that is not counted")
    slower = Section(f"Inputs that became much slower (over {SLOWER} times, and over {SLOWER_SECONDS} s more)")
    rest = Section("Everything else", folded=True)
    fields, not_complete, results, unchanged, failures, compared = set(), [], 0, 0, 0, 0

    for item, (base, new) in zip(items, pairs, strict=True):
        if base.problem or new.problem or base.messages != new.messages:
            # a base that rejects the input, such as an option that is new, does not excuse a crash
            only_new = bool(new.problem and not base.problem) or (new.killed and not base.killed)
            failures += only_new
            sides = [
                [(run.problem or f"{len(run.entries)} results", ""), *((m, "") for m in run.messages)]
                for run in (base, new)
            ]
            failed.rows.append(Row("ONLY THE NEW TOOL FAILS" if only_new else "", [item.label], *sides))
        elif base.messages:
            not_complete.append(f"{item.label}: {'; '.join(base.messages)}")
        if base.problem or new.problem:
            continue
        compared += 1
        if is_slower(base, new):
            slower.rows.append(Row("", [item.label], *([(f"{run.seconds:.1f} s", "")] for run in (base, new))))
        if base.entries and new.entries:
            fields |= set().union(*base.entries) ^ set().union(*new.entries)
        if not base.entries and not new.entries:
            not_complete.append(f"{item.label}: no results")
        results += len(base.entries)

        rows = {}  # the same change in one file is one row
        for old_entry, new_entry, counts in matched(base.entries, new.entries):
            label = ""
            if new_entry is None:
                section = gone
            elif old_entry is None:
                section, label = rest, "new result"
            elif not difference(old_entry, new_entry):
                unchanged += 1
                continue
            elif not new_entry["incomplete"]:
                section = complete
            elif signs(old_entry) - signs(new_entry):
                section = lost
            else:
                section, label = rest, "lower" if is_lower(old_entry, new_entry) else "changed"
            # ignored: matched() gives at least one of the two, which the types cannot say
            entry: Entry = old_entry or new_entry  # ty: ignore[invalid-assignment]
            place = f"{PurePath(entry['file']).name}:{entry['line']}"
            where = f"{place} {entry['function']}{entry['parameters']}"
            if max(counts) > 1:
                where += f" [one of {counts[0]} in the base and {counts[1]} now]"
            names = {*KEY, "source", "all_code_analyzed"} - {*difference(old_entry or entry, new_entry or entry)}
            costs = [e and {f: v for f, v in e.items() if f not in names} for e in (old_entry, new_entry)]
            key = section.title, label, entry["file"], json.dumps(costs, sort_keys=True)
            if key not in rows:
                sides = describe(old_entry, new_entry), describe(new_entry, old_entry)
                rows[key] = Row(label, [item.label], *sides)
                section.rows.append(rows[key])
            rows[key].where.append(where)
        for row in rows.values():
            row.label = f"{row.label + ' in ' if row.label else ''}{row.where.pop(0)}"

    if not compared:
        raise NotComparedError(f"neither of the {len(items)} inputs has a result of both tools", failed)
    if not results:
        raise NotComparedError("the base has no results for any input", failed)
    rest.rows.sort(key=lambda row: not row.label.startswith("lower"))
    lower = sum(len(row.where) for row in rest.rows if row.label.startswith("lower"))
    if lower:
        rest.title += f" ({lower} are lower, but still incomplete)"
    seconds = [sum(run.seconds for run in runs) for runs in zip(*pairs, strict=True)]
    intro = [
        f"{compared} of {len(items)} inputs compared, with {results} results of the base. {unchanged} did not change.",
        f"Time: {seconds[0]:.1f} s with the base, {seconds[1]:.1f} s with the new tool.",
    ]
    if failures:
        intro.insert(0, f"The new tool crashes, fails or exceeds the limit on {failures} inputs. The base does not.")
    if fields:
        intro.append(f"Not compared, because only one tool prints it: {', '.join(sorted(fields))}.")
    intro += [f"The same with both tools: {text}" for text in not_complete]
    return Report(intro, [failed, gone, complete, lost, slower, rest], failures)


# --- output


def printable(text: str) -> str:
    """Names come from the analyzed code: they must not control the terminal."""
    return "".join(c if c.isprintable() else ascii(c)[1:-1] for c in text)


def excerpt(text: str, other: str) -> str:
    """What fits in the summary, and includes the first difference with the other text"""
    if len(text) <= LONG:
        return text
    same = len(list(takewhile(lambda pair: pair[0] == pair[1], zip(text, other, strict=False))))
    start = min(max(same - 40, 0), len(text) - LONG) if other else 0
    end = start + LONG
    return f"{'…' * (start > 0)}{text[start:end]}{'…' * (end < len(text))} ({len(text)} characters)"


def as_text(report: Report) -> str:
    """Everything, for the log"""
    lines = [printable(line) for line in report.intro]
    for section in report.sections:
        lines += ["", f"{section.title}: {section.count()}"]
        for row in section.rows:
            lines.append("")
            if row.label:
                lines.append(f"  {printable(row.label)}")
            lines += [f"  {printable(where)}" for where in row.where]
            for name, side in ("base", row.old), ("new", row.new):
                lines += [f"    {name}: {printable(text)}" for text, _ in side]
    return "\n".join(lines)


def escaped(text: str) -> str:
    """As text in Markdown and HTML: without special characters, nothing in it is a link, a tag or the end of a cell."""
    return "".join(c if c.isalnum() or c in " ,()" else f"&#{ord(c)};" for c in printable(text))


def code(text: str, other: str = "") -> str:
    return f"<code>{escaped(excerpt(text, other))}</code>"


def as_markdown(report: Report) -> str:
    """For the job summary of GitHub, which has a limit"""
    lines = ["## Results of the base and of this change", ""]
    lines += [f"- {escaped(excerpt(line, ''))}" for line in report.intro[:50]]
    if len(report.intro) > 50:
        lines.append(f"- and {len(report.intro) - 50} more lines, in the log of this step")
    lines += ["", "| what | how many |", "|---|---|", *(f"| {s.title} | {s.count()} |" for s in report.sections)]
    size = len("\n".join(lines).encode())
    full = False
    for section in report.sections:
        if not section.rows:
            continue
        title = f"{section.title}: {section.count()}"
        lines += ["", *(["<details>", f"<summary>{title}</summary>"] if section.folded else [f"### {title}"]), ""]
        lines += ["| where | base | this change |", "|---|---|---|"]
        for number, row in enumerate(section.rows):
            where = [f"<b>{escaped(excerpt(row.label, ''))}</b>"] if row.label else []
            where += [code(name) for name in row.where[:FEW]]
            if len(row.where) > FEW:
                where.append(f"and {len(row.where) - FEW} more, in the log of this step")
            cells = [where, *([code(*texts) for texts in side] for side in (row.old, row.new))]
            line = f"| {' | '.join('<br>'.join(cell) for cell in cells)} |"
            full = full or size + len(line.encode()) + 1 > SUMMARY_BYTES
            if full:
                left = sum(len(r.where) for r in section.rows[number:])
                lines += ["", f"**{left} more do not fit here. They are in the log of this step.**"]
                break
            size += len(line.encode()) + 1
            lines.append(line)
        if section.folded:
            lines += ["", "</details>"]
    return "\n".join(lines) + "\n"


def positive(text: str) -> float:
    if not (value := float(text)) > 0:
        raise ValueError
    return value


def main(arguments: list[str] | None = None) -> int:
    given = arguments = sys.argv[1:] if arguments is None else arguments
    flags = ["--", "-std=c++23"]
    if "--" in arguments:
        at = arguments.index("--")
        arguments, flags = arguments[:at], arguments[at:]
    parser = argparse.ArgumentParser(
        description="Show how the results of two versions of csa-complexity differ on the same code. "
        "Compiler flags can follow after `--` (default: -std=c++23).",
        epilog="Exit status: 0 compared, 1 only the new tool fails on an input, 2 not compared.",
    )
    parser.add_argument("base", help="the tool to compare with")
    parser.add_argument("new", help="the tool with the change")
    parser.add_argument("paths", nargs="+", metavar="path", help="a file, or a directory with .cpp files")
    parser.add_argument("-p", metavar="directory", help="use its compile_commands.json instead of compiler flags")
    parser.add_argument("--option", action="append", default=[], help="for both tools: --option=--path-filter=/a/")
    parser.add_argument("--jobs", type=int, default=2, help="inputs at the same time (default: 2)")
    parser.add_argument("--timeout", type=positive, default=120, help="seconds for each run (default: 120)")
    parser.add_argument("--summary", metavar="file", help="also write the report as Markdown, at most 1 MB")
    options = parser.parse_args(arguments)
    if options.jobs < 1:
        parser.error("--jobs must be at least 1")
    if options.p and "--" in given:
        parser.error("compiler flags after -- cannot be combined with -p")
    if options.p:
        flags = ["-p", os.path.abspath(options.p)]  # noqa: PTH100 - pathlib keeps ".." or follows links
    try:
        try:
            # pathlib keeps ".." or follows links, and "./tool" must not become "tool", which is looked up in PATH
            tools = [os.path.abspath(tool) for tool in (options.base, options.new)]  # noqa: PTH100
            for tool in tools:
                if not (Path(tool).is_file() and os.access(tool, os.X_OK)):
                    raise NotComparedError(f"{tool} is not a program")
            items = inputs(options.paths, flags, options.option)
            report, status = compare(tools, items, options.jobs, options.timeout), 0
            if report.failures:
                status = 1
        except NotComparedError as error:
            report, status = Report([f"NOTHING WAS COMPARED: {error.args[0]}"], [*error.args[1:]], 0), 2
        print(as_text(report), flush=True)
        if options.summary:
            Path(options.summary).write_text(as_markdown(report), encoding="utf-8")
        return status
    except Exception:  # noqa: BLE001 - Python would exit with 1, which has another meaning
        traceback.print_exc()
        return 2


if __name__ == "__main__":
    sys.exit(main())
