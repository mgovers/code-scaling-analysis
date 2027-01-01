# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Compare the results of csa-complexity for two versions of a code base, and report which functions got worse.

Usage: compare.py [options] old.json new.json. Both files are the output of `csa-complexity --json`, of the same version
of the tool with the same options. Exit status: 0 if nothing got worse, 1 if something did, 2 if the results cannot be
compared, or not completely. The README describes the rules and what they hide.

How the entries of a source function, one per overload and template instance, are matched:

 1. by name, types of the parameters and file, without directories and line numbers;
 2. what is left, by name and types only: the function can have moved to another file;
 3. what is left after that is one set, such as instances for a type that has a new name.

Entries that this does not tell apart, such as instances for two lambdas, are a set: equal ones are matched first, the
others from cheap to expensive. If a set has another number of entries, nobody can say which one is new. All that are
left are then compared with the most expensive old one.
"""

import argparse
import json
import re
import sys
import tomllib
import traceback
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from functools import cache
from itertools import zip_longest
from pathlib import Path, PurePath
from typing import TYPE_CHECKING, TypedDict

if TYPE_CHECKING:
    from collections.abc import Callable, Iterable, Iterator

LEVELS = {"worse": "RED", "unknown": "YELLOW", "terms": "listed"}  # from bad to harmless
FEW = 5  # how many of the changes that raise no alarm the text shows

type Term = tuple[Factor, ...]  # sorted
type Growth = tuple[int, int]  # how many sizes are multiplied, and how many logarithms


class NotComparableError(Exception):
    pass


# --- reading a result


# what is expected of the JSON output, not checked: read_result reports an entry that does not fit.
# `class` is a keyword, so this one cannot be written as a class
RawEntry = TypedDict(
    "RawEntry",
    {
        "function": str,
        "parameters": str,
        "source": str,
        "file": str,
        "line": int,
        "class": str,
        "big_o": str,
        "terms": list[list["RawFactor"]],
        "not_counted": list[str],
        "recursive": bool,
        "incomplete": bool,
        "all_code_analyzed": bool,
    },
)


class RawFactor(TypedDict):
    symbol: str
    kind: str
    log: bool
    exponent: int
    place: str | None


def normalized(text: str, number: str = "") -> str:
    """Without what changes if code moves: the line numbers of what has no name."""
    text = re.sub(r"\b(iter|lambda|call)@\d*", rf"\1@{number}", text)
    return re.sub(r" at ([^:]*):\d+:\d+\)", r" at \1)", text)


@dataclass(frozen=True, order=True)
class Factor:
    symbol: str  # normalized
    kind: str
    log: bool
    exponent: int


def growth(term: Term, *left_out: str) -> Growth:
    """(how many sizes are multiplied, how many logarithms), without some kinds of factors"""
    counted = [f for f in term if f.kind not in left_out]
    return sum(f.exponent for f in counted if not f.log), sum(f.exponent for f in counted if f.log)


def symbols(term: Term) -> set[str]:
    return {f.symbol for f in term}


def shape(term: Term) -> tuple[tuple[str, bool, int], ...]:
    """what is left if sizes have other names. What is unknown keeps its name: another one is another cost"""
    return tuple(sorted((f.symbol if f.kind == "unknown" else f.kind, f.log, f.exponent) for f in term))


def is_covered_by(term: Term, other: Term) -> bool:
    """whether `term` grows no faster than `other`, whatever the sizes are"""
    exponents = {(f.symbol, f.log): f.exponent for f in other}
    return all(exponents.get((f.symbol, f.log), 0) >= f.exponent for f in term)


@dataclass
class Cost:
    class_name: str
    known: Growth  # the growth that the class is about
    total: Growth  # also with loops of which the size is not known
    terms: Counter[Term]
    # what is not counted or not known -> for each of them the growth of what it is multiplied with, sorted
    gaps: dict[str, tuple[Growth, ...]]
    incomplete: bool = False

    def key(self) -> tuple[Growth, Growth, list[tuple[str, tuple[Growth, ...]]], list[tuple[Term, int]]]:
        return self.known, self.total, sorted(self.gaps.items()), sorted(self.terms.items())


@dataclass
class Entry:
    name: str
    parameters: str
    source: str  # the name without template arguments
    file: str
    line: int
    cost: Cost
    # term or gap -> how it was printed: more than one if they only differ in line numbers
    printed: dict[Term | str, list[str]]
    length: int  # of the formula


def names_with_places(gaps: Iterable[tuple[str, str | None]]) -> list[str]:
    """How to print these (symbol, place): with the place only if the symbol does not tell them apart."""
    count = Counter(symbol for symbol, _ in gaps)
    # ignored: it is assumed that a symbol with several places has none that is None, which the types cannot say
    return [f"{symbol} ({PurePath(place).name})" if count[symbol] > 1 else symbol for symbol, place in gaps]  # ty: ignore[invalid-argument-type]


def read_entry(raw: RawEntry) -> Entry:
    terms, printed = Counter(), defaultdict(list)
    # Gap -> (symbol, place) -> growth. A place only tells two of them apart, and is not compared with the other version
    times = defaultdict(dict)
    for symbol in raw["not_counted"]:
        times[normalized(symbol)] = {(symbol, None): (0, 0)}
    for factors in raw["terms"]:
        exponents = Counter()
        texts = []
        for f in factors:
            exponents[normalized(f["symbol"]), f["kind"], f["log"]] += f["exponent"]
            text = f"log({f['symbol']})" if f["log"] else f["symbol"]
            texts.append(text + (f"^{f['exponent']}" if f["exponent"] > 1 else ""))
        term = tuple(sorted(Factor(*key, n) for key, n in exponents.items()))
        terms[term] += 1
        text = "*".join(texts) or "1"
        if text not in printed[term]:
            printed[term].append(text)
        for f in factors:
            place = f["place"]
            if f["kind"] in ("unknown", "iterations", "depth"):
                same = times[normalized(f["symbol"])]
                same[f["symbol"], place] = max(same.get((f["symbol"], place), (0, 0)), growth(term, "unknown"))
    printed.update((gap, names_with_places(same)) for gap, same in times.items())
    gaps = {gap: tuple(sorted(same.values(), reverse=True)) for gap, same in times.items()}
    if raw["recursive"]:
        gaps["(recursion)"] = ((0, 0),)
    return Entry(
        name=normalized(raw["function"]),
        parameters=normalized(raw["parameters"]),
        source=raw["source"],
        file=PurePath(raw["file"]).name,
        line=raw["line"],
        cost=Cost(
            class_name=raw["class"],
            known=max(growth(t, "iterations", "unknown") for t in terms),
            total=max(growth(t, "unknown") for t in terms),
            terms=terms,
            gaps=gaps,
            incomplete=raw["incomplete"],
        ),
        printed=dict(printed),
        length=len(raw["big_o"]),
    )


def read_result(path: str) -> tuple[list[Entry], bool]:
    """The entries, and whether they are of all code."""
    try:
        raw = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise NotComparableError(f"{path} cannot be read: {error}") from error
    if not isinstance(raw, list) or not raw:
        raise NotComparableError(f"{path} has no functions")
    entries = []
    for number, item in enumerate(raw):
        try:
            entries.append(read_entry(item))
            complete = item["all_code_analyzed"]
        except (KeyError, TypeError, AttributeError, ValueError) as error:
            raise NotComparableError(
                f"{path}: entry {number} is not a result of this version of csa-complexity --json ({error!r}). "
                "Analyze the code again"
            ) from error
    return entries, complete


# --- the configuration


@dataclass
class Config:
    functions: list[str] | None = None  # patterns of source functions. None: all of them
    harmless: dict[str, str] = field(default_factory=dict)  # name or pattern -> reason

    def is_chosen(self, source: str) -> bool:
        return self.functions is None or any(matches(p, source) for p in self.functions)

    def is_harmless(self, gap: str) -> bool:
        name = gap[len("unknown(") : -1] if gap.startswith("unknown(") else gap
        return any(matches(p, name) for p in self.harmless)


@cache
def matches(pattern: str, name: str) -> bool:
    """`*` is any text. Nothing else is special, because names have brackets: `operator[]`."""
    return re.fullmatch(".*".join(map(re.escape, pattern.split("*"))), name) is not None


def read_config(path: str) -> Config:
    try:
        raw = tomllib.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise NotComparableError(f"{path} cannot be read: {error}") from error
    if unexpected := raw.keys() - {"functions", "harmless"}:
        raise NotComparableError(f"{path}: unknown key {', '.join(sorted(unexpected))}")
    config = Config(raw.get("functions"), raw.get("harmless", {}))
    functions = config.functions
    is_list = functions and isinstance(functions, list) and all(isinstance(f, str) for f in functions)
    if functions is not None and not is_list:
        raise NotComparableError(f"{path}: `functions` must be a list of names")
    if not isinstance(config.harmless, dict) or not all(
        isinstance(reason, str) and reason.strip() for reason in config.harmless.values()
    ):
        raise NotComparableError(f'{path}: every line in [harmless] must be "<function>" = "<reason>"')
    return config


# --- matching


def grouped[K](entries: Iterable[Entry], key: Callable[[Entry], K]) -> defaultdict[K, list[Entry]]:
    groups = defaultdict(list)
    for entry in entries:
        groups[key(entry)].append(entry)
    return groups


def most_expensive(costs: list[Cost]) -> Cost:
    """at least as expensive as each of the costs, in every respect"""
    first = max(costs, key=lambda c: c.known)
    terms, gaps = Counter(), {}
    for cost in costs:
        terms |= cost.terms
        for gap, times in cost.gaps.items():
            gaps[gap] = tuple(max(pair) for pair in zip_longest(times, gaps.get(gap, ()), fillvalue=(0, 0)))
    total, incomplete = max(c.total for c in costs), any(c.incomplete for c in costs)
    return Cost(first.class_name, first.known, total, terms, gaps, incomplete)


@dataclass
class Matching:
    # (old cost, new entry, whether they belong together)
    pairs: list[tuple[Cost, Entry, bool]] = field(default_factory=list)
    added: int = 0  # new entries without a counterpart
    lost: int = 0  # old ones
    renamed: int = 0  # pairs with another name or other parameters

    def match_set(self, old: list[Entry], new: list[Entry], all_old: list[Entry]) -> None:
        """Match entries that cannot be told apart."""

        def by_cost(e: Entry) -> str:
            return repr(e.cost.key())

        left = grouped(old, by_cost)
        new = [e for e in new if not (left[by_cost(e)] and left[by_cost(e)].pop())]
        old = [e for entries in left.values() for e in entries]
        if len(old) == len(new):
            old.sort(key=lambda e: e.cost.key())
            new.sort(key=lambda e: e.cost.key())
            self.pairs += [(a.cost, b, True) for a, b in zip(old, new, strict=True)]
        else:
            self.added += len(new)
            self.lost += len(old)
            bound = most_expensive([e.cost for e in old or all_old])
            self.pairs += [(bound, e, False) for e in new]


def match(all_old: list[Entry], all_new: list[Entry]) -> Matching:
    """Match the entries of one source function: see the start of this file."""
    matching, old, new = Matching(), all_old, all_new
    for key in (lambda e: (e.name, e.parameters, e.file)), (lambda e: (e.name, e.parameters)):
        a, b = grouped(old, key), grouped(new, key)
        for group in sorted(a.keys() & b.keys()):
            matching.match_set(a[group], b[group], all_old)
        old = [e for e in old if key(e) not in b]
        new = [e for e in new if key(e) not in a]
    matching.renamed = min(len(old), len(new))
    matching.match_set(old, new, all_old)
    return matching


# --- comparing


@dataclass
class Change:
    function: str
    file: str
    line: int
    level: str
    chosen: bool
    certain: bool  # not compared with the most expensive old entry, for lack of a counterpart
    old: Cost
    new: Cost
    terms: dict[Term, str]  # the new terms, those that grow fastest first -> as printed
    gaps: dict[str, str]  # new costs that are not counted or unknown, as printed -> why they are new
    gone: list[str]  # and those that are not there any more, which can be the same under another name
    length: int
    instances: int = 1
    same_change: Change | None = None  # the smallest other function with the same change

    def place(self) -> str:
        return f"{self.file}:{self.line}"

    @property
    def is_alarm(self) -> bool:
        return self.chosen and self.level != "terms"


def shorten(items: list[str]) -> list[str]:
    return items if len(items) <= 4 else [*items[:3], f"and {len(items) - 3} more"]


def new_terms(old: Cost, new: Cost) -> list[Term]:
    """The terms that are new, except those that only have other names in them, and those that an old term covers: `n`
    does not show in the formula of `n^2 + n`."""
    before, after = ({s for term in cost.terms for s in symbols(term)} for cost in (old, new))
    gone = Counter(shape(t) for t in (old.terms - new.terms).elements() if symbols(t) - after)
    result = []
    for term in (new.terms - old.terms).elements():
        if gone[shape(term)] and symbols(term) - before:
            gone[shape(term)] -= 1
        elif not any(is_covered_by(term, t) for t in old.terms if t != term):
            result.append(term)
    return result


def new_gaps(old: Cost, entry: Entry, config: Config) -> dict[str, str]:
    """What is not known or not counted, and was not there, or fewer times. As printed -> why."""
    gaps = {}
    for gap, times in entry.cost.gaps.items():
        if config.is_harmless(gap):
            continue
        printed = ", ".join(shorten(entry.printed.get(gap, [gap])))
        old_times = old.gaps.get(gap, ())
        if len(times) > len(old_times):
            gaps[printed + (f" ({len(times)} instead of {len(old_times)})" if old_times else "")] = "new"
        # nobody can say which one is which, but if each has an old one that is as large, this holds for the sorted ones
        elif any(new > old for new, old in zip(times, old_times, strict=False)):
            gaps[printed] = "multiplied by more sizes"
    return gaps


def difference(old: Cost, entry: Entry, certain: bool, config: Config) -> Change | None:
    """How `entry` is worse than the cost `old`, or None."""
    new, gaps = entry.cost, new_gaps(old, entry, config)
    worse = new.known > old.known or new.total > old.total
    if worse:  # also a term that has other names only
        fresh = new.terms - old.terms
        terms = [t for t in fresh if growth(t, "iterations", "unknown") > old.known or growth(t, "unknown") > old.total]
    else:
        terms = new_terms(old, new)
    if not (worse or gaps or terms):
        return None
    # terms that only differ in line numbers cannot be told apart
    printed = {t: " or ".join(shorten(entry.printed[t])) for t in terms}
    terms.sort(key=lambda t: (*(-n for n in growth(t, "unknown")), len(printed[t]), printed[t]))
    return Change(
        function=entry.source,
        file=entry.file,
        line=entry.line,
        level="worse" if worse else "unknown" if gaps else "terms",
        chosen=config.is_chosen(entry.source),
        certain=certain,
        old=old,
        new=new,
        terms={t: printed[t] for t in terms},
        gaps=gaps,
        gone=sorted(normalized(g, "N") for g in old.gaps.keys() - new.gaps.keys()),
        length=entry.length,
    )


def merged(changes: list[Change]) -> Change:
    """One change for a source function: the worst, and of equally bad ones the one with the shortest formula."""

    def badness(change: Change) -> tuple[int, list[int], bool, int, int]:
        fastest = [-n for n in change.new.total] if change.level == "worse" else []
        return list(LEVELS).index(change.level), fastest, not change.certain, change.length, change.line

    first = min(changes, key=badness)
    first.instances = len(changes)
    for change in changes:
        first.gaps = change.gaps | first.gaps
    return first


def find_same_change(changes: list[Change]) -> None:
    """A change shows in all callers. Find the smallest function that has it, which is most likely where it is made."""

    def unqualified(term: Term) -> Counter[str]:  # the caller has the function in front of a variable of what it calls
        parts = Counter()
        for f in term:
            parts[re.sub(r"(?:\boperator\W{1,3}|[~\w@]+)::", "", f.symbol)] += f.exponent
        return parts

    by_length = sorted(((c, [unqualified(t) for t in c.terms]) for c in changes), key=lambda p: p[0].length)
    for change, terms in by_length:
        for other, others in by_length:
            if other is change:
                break
            if not other.certain:  # it may only look like a change
                continue
            if change.level == other.level == "worse":
                same = any(a <= b for a in others for b in terms)
            else:
                same = change.level == "unknown" and other.gaps.keys() & change.gaps.keys()
            if same:
                change.same_change = other
                break


@dataclass
class Report:
    problems: list[str] = field(default_factory=list)  # why the results cannot be compared, or not completely
    notes: list = field(default_factory=list)
    changes: list[Change] = field(default_factory=list)
    checked: int = 0  # chosen functions that both results have
    new: int = 0
    removed: int = 0

    def alarms(self, level: str) -> list[Change]:
        return [c for c in self.changes if c.is_alarm and c.level == level]

    def exit_status(self, yellow_passes: bool) -> int:
        if self.problems:
            return 2
        return int(bool(self.alarms("worse") or (self.alarms("unknown") and not yellow_passes)))


def lost_functions(before: dict[str, list[Entry]], after: dict[str, list[Entry]], config: Config) -> Iterator[str]:
    """a name that has disappeared must not end the check"""

    def last(source: str) -> str:
        return source.rpartition("::")[2]

    for pattern in config.functions or []:
        lost = sorted(s for s in before.keys() - after.keys() if matches(pattern, s))
        for source in lost:
            alike = sorted(s for s in after.keys() - before.keys() if last(s) == last(source))[:3]
            hint = f". New with the same last name: {', '.join(alike)}" if alike else ""
            yield f"the chosen function {source} does not exist any more{hint}"
        if not lost and not any(matches(pattern, s) for s in after):
            yield f"no function has the chosen name {pattern} (written without template arguments)"


def describe_matching(source: str, old: list[Entry], new: list[Entry], matching: Matching) -> str | list[str]:
    """what is not certain about the entries of a function, or None"""
    parts = []
    if matching.added:
        parts.append(f"{matching.added} new without a counterpart, compared with the most expensive old one")
    if matching.lost:
        parts.append(f"{matching.lost} old without a counterpart, which may be gone")
    if matching.renamed:
        parts.append(f"{matching.renamed} with another name or other parameters, matched by cost")
    return parts and f"{source} has {len(old)} old and {len(new)} new overloads or instances: {'; '.join(parts)}"


def compare(old: tuple[list[Entry], bool], new: tuple[list[Entry], bool], config: Config) -> Report:
    report = Report()
    for name, (_, complete) in (("old", old), ("new", new)):
        if not complete:
            report.problems.append(
                f"not all code of the {name} version was analyzed: it has compile errors, or a file is missing. "
                "csa-complexity names the files"
            )
    before, after = (grouped(entries, lambda e: e.source) for entries, _ in (old, new))
    both = before.keys() & after.keys()
    report.new, report.removed = len(after) - len(both), len(before) - len(both)
    if 2 * len(both) < max(len(before), len(after)):
        report.problems.append(
            f"only {len(both)} functions are in both results, of {len(before)} old and {len(after)} new ones"
        )
    report.problems += lost_functions(before, after, config)
    if config.functions:
        for source in sorted(after.keys() - both):
            if config.is_chosen(source):
                report.notes.append(f"the chosen function {source} is new, so there is nothing to compare it with")

    others = 0
    for source in sorted(both):
        chosen = config.is_chosen(source)
        report.checked += chosen
        matching = match(before[source], after[source])
        if changes := [c for pair in matching.pairs if (c := difference(*pair, config))]:
            report.changes.append(merged(changes))
        if not (chosen and config.functions):
            others += bool(matching.added)
        elif note := describe_matching(source, before[source], after[source], matching):
            report.notes.append(note)
    if others:
        report.notes.append(
            f"{others} {'other ' if config.functions else ''}functions have new overloads or instances without a "
            "counterpart, compared with the most expensive old one"
        )
    find_same_change(report.changes)
    order = list(LEVELS)
    report.changes.sort(key=lambda c: (not c.is_alarm, order.index(c.level), not c.chosen, c.length, c.function))
    return report


# --- output


def describe(cost: Cost, other: Cost) -> str:
    at_least = "at least " if cost.incomplete else ""
    name = cost.class_name
    # the class does not show everything: `polynomial`, or loops of which the size is not known
    if name == other.class_name:
        name += f" of degree {cost.total[0]}" + (f" with {cost.total[1]} logarithms" if cost.total[1] else "")
    return at_least + name


def as_text(report: Report, yellow_passes: bool, show_all: bool) -> str:
    worse, unknown = report.alarms("worse"), report.alarms("unknown")
    status = report.exit_status(yellow_passes)
    head = {0: "OK", 1: "WORSE" if worse else "CHECK", 2: "NOT COMPARABLE"}[status]
    counts = f"{report.checked} functions compared, {len(worse)} worse, {len(unknown)} with a new unknown cost"
    lines = [f"{head}  {counts} ({report.new} functions are new, {report.removed} are gone)"]
    lines += [f"PROBLEM  {p}" for p in report.problems]

    def add(change: Change) -> None:
        shift = ""
        if change.level == "worse":
            shift = f"  {describe(change.old, change.new)} -> {describe(change.new, change.old)}"
        times = f"  ({change.instances} instances)" if change.instances > 1 else ""
        label = LEVELS[change.level] if change.is_alarm else "     -"
        lines.append(f"{label:<8}{change.function}  {change.place()}{shift}{times}")
        lines.extend(f"          new: {term}" for term in shorten([*change.terms.values()]))
        for why in ("new", "multiplied by more sizes"):
            if gaps := sorted(g for g, w in change.gaps.items() if w == why):
                lines.append(f"          {why}, not counted or unknown: {', '.join(shorten(gaps))}")
        if change.gaps and change.gone:
            lines.append(f"          not there any more: {', '.join(shorten(change.gone))}")
        if change.is_alarm and (other := change.same_change):
            lines.append(f"          smallest function with the same change: {other.function}  {other.place()}")

    for change in worse + unknown:
        lines.append("")
        add(change)
    quiet = [c for c in report.changes if not c.is_alarm]
    for title, changes in (
        ("Worse, but not chosen", [c for c in quiet if c.level == "worse"]),
        ("New unknown cost, but not chosen", [c for c in quiet if c.level == "unknown"]),
        ("New terms that do not raise the degree", [c for c in quiet if c.level == "terms"]),
    ):
        if changes:
            lines += ["", f"{title}: {len(changes)}"]
            for change in changes if show_all else changes[:FEW]:
                add(change)
            if len(changes) > FEW and not show_all:
                lines.append(f"     - and {len(changes) - FEW} more (--all shows them)")
    if report.notes:
        lines += ["", *(f"Note: {n}" for n in report.notes)]
    if status == 0:
        lines += [
            "",
            "This is about how the counted cost grows. It does not see constant factors, nor more of a cost that was",
            "not counted before.",
        ]
    # names come from the analyzed code: they must not control the terminal
    return "\n".join("".join(c if c.isprintable() else ascii(c)[1:-1] for c in line) for line in lines)


def as_markdown(report: Report, yellow_passes: bool, show_all: bool) -> str:
    # in a code block, nothing in a name is a link or a mention
    return "```text\n" + as_text(report, yellow_passes, show_all).replace("```", "'''") + "\n```"


def as_json(report: Report, yellow_passes: bool, _: bool) -> str:
    def change(c: Change) -> dict[str, object]:
        return {
            "function": c.function,
            "file": c.file,
            "line": c.line,
            "change": c.level,
            "chosen": c.chosen,
            "old_class": c.old.class_name,
            "new_class": c.new.class_name,
            "old_degree": c.old.total[0],
            "new_degree": c.new.total[0],
            "new_terms": [*c.terms.values()],
            "new_unknown": c.gaps,
            "gone_unknown": c.gone,
            "instances": c.instances,
            "same_change_in": c.same_change and f"{c.same_change.function} {c.same_change.place()}",
        }

    return json.dumps(
        {
            "exit_status": report.exit_status(yellow_passes),
            "problems": report.problems,
            "notes": report.notes,
            "compared": report.checked,
            "new_functions": report.new,
            "removed_functions": report.removed,
            "changes": [change(c) for c in report.changes],
        },
        indent=2,
    )


FORMATS = {"text": as_text, "markdown": as_markdown, "json": as_json}


def main(arguments: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Report which functions got worse between two results of csa-complexity --json.",
        epilog="Exit status: 0 nothing worse, 1 worse, 2 not comparable.",
    )
    parser.add_argument("old", help="result of the old version")
    parser.add_argument("new", help="result of the new version")
    parser.add_argument("--config", help="TOML file with the chosen functions and the harmless library functions")
    parser.add_argument("--format", choices=FORMATS, default="text")
    parser.add_argument("--all", action="store_true", help="show all changes that raise no alarm, not only a few")
    parser.add_argument(
        "--yellow-passes",
        action="store_true",
        help="exit with 0 if there are new unknown costs, but nothing is worse",
    )
    options = parser.parse_args(arguments)
    try:
        try:
            config = read_config(options.config) if options.config else Config()
            report = compare(read_result(options.old), read_result(options.new), config)
        except NotComparableError as error:
            report = Report(problems=[str(error)])
        print(FORMATS[options.format](report, options.yellow_passes, options.all), flush=True)
        return report.exit_status(options.yellow_passes)
    except Exception:  # noqa: BLE001 - Python would exit with 1, which means worse
        traceback.print_exc()
        return 2


if __name__ == "__main__":
    sys.exit(main())
