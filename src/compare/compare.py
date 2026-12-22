# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Compare the results of csa-complexity for two versions of a code base, and report which functions got worse.

Usage: compare.py [options] old.json new.json. Both files are the output of `csa-complexity --json`, of the same version
of the tool with the same options. Exit status: 0 if nothing got worse, 1 if something did, 2 if the results cannot be
compared, or not completely. The README describes the rules and what they hide.

How entries are matched. A result has one entry per overload and template instance. An entry does not say what its
parameters are, so overloads can only be told apart by where they are.

 1. Entries belong together if their names are the same without directories and line numbers.
 2. Of those, entries in the same file are matched in the order of the source, if both versions have as many of them.
    Entries at one place are a set: equal ones are matched first, the others from cheap to expensive.
 3. What is left of a source function, such as instances for a type that has a new name, is one set as well.
 4. If the numbers differ, nobody can say which entry is new. All that are left are then compared with the most expensive
    old one, and the report says so.
"""

import argparse
import json
import re
import sys
import tomllib
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from functools import cache
from pathlib import Path, PurePath

LEVELS = ("worse", "unknown", "terms")  # from bad to harmless
COLORS = {"worse": "RED", "unknown": "YELLOW", "terms": "listed"}
FEW = 5  # how many of the changes that raise no alarm the text shows


class NotComparable(Exception):
    pass


# --- reading a result


def normalized(text):
    """Without what changes if code moves: line numbers, and directories in the names of lambdas."""
    text = re.sub(r"\b(iter|lambda)@\d+", r"\1@", text)
    return re.sub(r" at (.*?):\d+:\d+\)", lambda m: f" at {PurePath(m[1]).name})", text)


TOKEN = re.compile(
    r"\boperator(?:<=>|<<=|>>=|->\*|<<|>>|<=|>=|->|<|>)(?=$|<|::|[ ,>)])"  # a bracket that is part of a name
    r"|->|'(?:\\.|[^'\\])+'|."
)


@cache
def source_function(name):
    """The name without template arguments. In those, parentheses are skipped as a whole: `(a > b)`."""
    kept, angles, parentheses = "", 0, 0
    for token in TOKEN.findall(name):
        if angles and token in "()":
            parentheses += 1 if token == "(" else -1
        elif parentheses:
            continue
        elif token == "<":
            angles += 1
        elif token == ">" and angles:
            angles -= 1
        elif not angles:
            kept += token
    return name if angles else kept


def split(text, separator):
    """Split at a separator outside brackets."""
    parts, start, depth = [], 0, 0
    for match in re.finditer(rf"[(\[{{]|[)\]}}]|{separator}", text):
        if match[0] in "([{":
            depth += 1
        elif match[0] in ")]}":
            depth -= 1
        elif depth == 0:
            parts.append(text[start : match.start()])
            start = match.end()
    return parts + [text[start:]]


@dataclass(frozen=True)
class Factor:
    symbol: str  # as printed
    exponent: int

    @property
    def is_log(self):
        return self.symbol.startswith("log(")

    @property
    def kind(self):
        inner = self.symbol[4:] if self.is_log else self.symbol
        if inner.startswith("unknown(") and not inner.startswith("unknown(...)"):
            return "unknown"
        found = re.match(r"(iter)@|(count|total|max|depth)\(", inner)
        return (found[1] or found[2]) if found else "size"


@dataclass(frozen=True)
class Term:
    factors: tuple

    def growth(self, *left_out):
        """(how many sizes are multiplied, how many logarithms), without some kinds of factors"""
        counted = [f for f in self.factors if f.kind not in left_out]
        return (
            sum(f.exponent for f in counted if not f.is_log),
            sum(f.exponent for f in counted if f.is_log),
        )

    def __str__(self):
        return "*".join(f"{f.symbol}^{f.exponent}" for f in self.factors)

    def symbols(self):
        return {f.symbol for f in self.factors}

    def is_covered_by(self, other):
        """whether it grows no faster than `other`, whatever the sizes are"""
        exponents = {f.symbol: f.exponent for f in other.factors}
        return all(exponents.get(f.symbol, 0) >= f.exponent for f in self.factors)

    def shape(self):
        """what is left if sizes have other names. What is unknown keeps its name: another one is another cost"""
        return tuple(
            sorted((f.symbol if f.kind == "unknown" else f.kind, f.is_log, f.exponent) for f in self.factors)
        )


@cache
def parse_term(text):
    factors, stars = [], ""
    for part in split(text, r"(?<! )\*"):
        if not part:  # `n**p` is `n` times `*p`
            stars += "*"
            continue
        symbol, power, exponent = part.rpartition("^")
        if not (power and exponent.isdigit()):
            symbol, exponent = part, "1"
        if stars + symbol != "1":
            factors.append(Factor(stars + symbol, int(exponent)))
        stars = ""
    return Term(tuple(sorted(factors, key=lambda f: (f.symbol, f.exponent))))


def class_name(growth):
    sizes, logs = growth
    if logs and sizes > 1:
        return "polynomial*log"
    if logs:
        return "linearithmic" if sizes else "logarithmic"
    return ("constant", "linear", "quadratic", "cubic")[sizes] if sizes < 4 else "polynomial"


@dataclass
class Cost:
    known: tuple  # the growth that the class is about
    total: tuple  # also with loops of which the size is not known, and with recursion
    terms: Counter  # normalized
    gaps: dict  # what is not counted or not known -> how many factors it is multiplied with
    incomplete: bool = False

    def key(self):
        return (
            self.known,
            self.total,
            tuple(sorted(self.gaps.items())),
            tuple(sorted((str(t), n) for t, n in self.terms.items())),
        )


@dataclass
class Entry:
    name: str  # normalized
    source: str  # without template arguments
    file: str
    line: int
    place: tuple  # of the function, then of the lambdas in its template arguments
    cost: Cost
    printed: dict  # normalized term or gap -> as printed
    length: int  # of the formula


@dataclass
class Result:
    entries: list
    unreadable: list = field(default_factory=list)  # source functions with a formula that was not understood
    compile_errors: bool | None = None  # None: the result does not say


def read_entry(raw):
    big_o = raw["big_o"]
    if not (big_o.startswith("O(") and big_o.endswith(")")):
        raise ValueError(big_o)
    terms, printed = Counter(), {}
    for text in split(big_o[2:-1], r" \+ "):
        term = parse_term(normalized(text))
        terms[term] += 1
        printed.setdefault(term, text)
    known = max(t.growth("iter", "unknown") for t in terms)
    if class_name(known) != raw["class"]:  # then the formula was taken apart in the wrong way
        raise ValueError(big_o)
    gaps = {normalized(g): 0 for g in raw["not_counted"] + raw["unknown"]}
    printed |= {normalized(g): g for g in raw["not_counted"] + raw["unknown"]}
    if raw["recursive"]:
        gaps["(recursion)"] = 0
    for term in terms:
        for factor in term.factors:
            if factor.kind == "unknown":
                gaps[factor.symbol] = max(gaps.get(factor.symbol, 0), sum(term.growth()))
            elif factor.kind == "depth":
                gaps.setdefault(factor.symbol, 0)
    total = max(t.growth("unknown") for t in terms)
    name = normalized(raw["function"])
    return Entry(
        name=name,
        source=source_function(name),
        file=PurePath(raw["file"]).name,
        line=raw["line"],
        place=(raw["file"], raw["line"], *map(int, re.findall(r":(\d+)(?=[:)])", raw["function"]))),
        cost=Cost(known, total, terms, gaps, raw["incomplete"]),
        printed=printed,
        length=len(big_o),
    )


def read_result(path):
    try:
        raw = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise NotComparable(f"{path} cannot be read: {error}") from error
    if not isinstance(raw, list) or not raw:
        raise NotComparable(f"{path} has no functions")
    result = Result([])
    said = []
    for number, item in enumerate(raw):
        try:
            result.entries.append(read_entry(item))
        except (KeyError, TypeError, AttributeError) as error:
            raise NotComparable(
                f"{path}: entry {number} is not a result of csa-complexity --json, or of an old version: {error!r}"
            ) from error
        except ValueError:
            result.unreadable.append(source_function(normalized(item["function"])))
        if "compile_errors" in item:
            said.append(bool(item["compile_errors"]))
    result.compile_errors = any(said) if said else None
    return result


# --- the configuration


@dataclass
class Config:
    functions: list | None = None  # patterns of source functions. None: all of them
    harmless: dict = field(default_factory=dict)  # name or pattern -> reason

    def patterns_for(self, source):
        return [p for p in self.functions or [] if matches(p, source)]

    def is_chosen(self, source):
        return self.functions is None or bool(self.patterns_for(source))

    def is_harmless(self, gap):
        name = gap[len("unknown(") : -1] if gap.startswith("unknown(") else gap
        return any(matches(p, name) for p in self.harmless)


@cache
def matches(pattern, name):
    """`*` is any text. Nothing else is special, because names have brackets: `operator[]`."""
    return re.fullmatch(".*".join(map(re.escape, pattern.split("*"))), name) is not None


def read_config(path):
    try:
        raw = tomllib.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise NotComparable(f"{path} cannot be read: {error}") from error
    if unexpected := raw.keys() - {"functions", "harmless"}:
        raise NotComparable(f"{path}: unknown key {', '.join(sorted(unexpected))}")
    config = Config(raw.get("functions"), raw.get("harmless", {}))
    functions = config.functions
    is_list = functions and isinstance(functions, list) and all(isinstance(f, str) for f in functions)
    if functions is not None and not is_list:
        raise NotComparable(f"{path}: `functions` must be a list of names")
    if not isinstance(config.harmless, dict) or not all(
        isinstance(reason, str) and reason.strip() for reason in config.harmless.values()
    ):
        raise NotComparable(f'{path}: every line in [harmless] must be "<function>" = "<reason>"')
    return config


# --- matching


def most_expensive(entries):
    """at least as expensive as each of the entries, in every respect"""
    costs = [e.cost for e in entries]
    gaps, terms = {}, Counter()
    for cost in costs:
        terms |= cost.terms
        for gap, times in cost.gaps.items():
            gaps[gap] = max(gaps.get(gap, 0), times)
    return Cost(
        max(c.known for c in costs), max(c.total for c in costs), terms, gaps, any(c.incomplete for c in costs)
    )


def match_set(old, new, all_old):
    """Match entries that cannot be told apart. Yields (old cost, new entry, whether that is certain)."""
    left = defaultdict(list)
    for entry in old:
        left[entry.cost.key()].append(entry)
    new = [e for e in new if not (left[e.cost.key()] and left[e.cost.key()].pop())]
    old = [e for entries in left.values() for e in entries]
    if len(old) == len(new):
        by_cost = lambda e: e.cost.key()
        for a, b in zip(sorted(old, key=by_cost), sorted(new, key=by_cost)):
            yield a.cost, b, True
    elif new:
        bound = most_expensive(old or all_old)
        for entry in new:
            yield bound, entry, False


def match(old, new):
    """Match the entries of one source function: see the start of this file."""

    def grouped(entries, key):
        groups = defaultdict(list)
        for entry in entries:
            groups[key(entry)].append(entry)
        return groups

    def common(key, inner, old_entries, new_entries):
        """apply `inner` to the groups that both have, and return the entries of the others"""
        a, b = grouped(old_entries, key), grouped(new_entries, key)
        for group in sorted(a.keys() & b.keys()):
            inner(a[group], b[group])
        return [[e for g in x.keys() - y.keys() for e in x[g]] for x, y in ((a, b), (b, a))]

    found = []

    def in_file(a, b):
        places_a, places_b = grouped(a, lambda e: e.place), grouped(b, lambda e: e.place)
        if len(places_a) == len(places_b):
            for p, q in zip(sorted(places_a), sorted(places_b)):
                found.extend(match_set(places_a[p], places_b[q], old))
        else:
            found.extend(match_set(a, b, old))

    def with_name(a, b):
        if Counter(e.cost.key() for e in a) == Counter(e.cost.key() for e in b):
            return  # the same, or in another order
        found.extend(match_set(*common(lambda e: e.file, in_file, a, b), old))

    found.extend(match_set(*common(lambda e: e.name, with_name, old, new), old))
    return found


# --- comparing


@dataclass
class Change:
    function: str
    file: str
    line: int
    level: str
    chosen: bool
    old: Cost
    new: Cost
    terms: list  # the new terms, as printed, those that grow fastest first
    parts: list  # the new terms as terms
    gaps: dict  # new costs that are not counted or unknown -> why they are new
    gone: list  # and those that are not there any more, which can be the same under another name
    length: int
    instances: int = 1
    same_change: "Change | None" = None  # the smallest other function with the same change

    def place(self):
        return f"{self.file}:{self.line}"

    @property
    def is_alarm(self):
        return self.chosen and self.level != "terms"


def new_terms(old, new):
    """The terms that are new, except those that only have other names in them, and those that an old term covers: `n`
    does not show in the formula of `n^2 + n`."""
    old_symbols = {s for t in old.terms for s in t.symbols()}
    new_symbols = {s for t in new.terms for s in t.symbols()}
    gone = Counter(t.shape() for t in (old.terms - new.terms).elements() if t.symbols() - new_symbols)
    result = []
    for term in (new.terms - old.terms).elements():
        if gone[term.shape()] and term.symbols() - old_symbols:
            gone[term.shape()] -= 1
        elif not any(term.is_covered_by(t) for t in old.terms if t != term):
            result.append(term)
    return result


def difference(old, entry, config):
    """How `entry` is worse than the cost `old`, or None."""
    new = entry.cost
    gaps = {}
    for gap, times in new.gaps.items():
        if config.is_harmless(gap):
            continue
        if gap not in old.gaps:
            gaps[entry.printed.get(gap, gap)] = "new"
        elif times > old.gaps[gap]:
            gaps[entry.printed.get(gap, gap)] = "more often"
    worse = new.known > old.known or new.total > old.total
    terms = new_terms(old, new)
    if worse:  # also a term that has other names only
        fresh = new.terms - old.terms
        terms = [t for t in fresh if t.growth("iter", "unknown") > old.known or t.growth("unknown") > old.total]
    if not (worse or gaps or terms):
        return None
    terms.sort(key=lambda t: (*(-n for n in t.growth("unknown")), len(entry.printed[t]), entry.printed[t]))
    return Change(
        function=entry.source,
        file=entry.file,
        line=entry.line,
        level="worse" if worse else "unknown" if gaps else "terms",
        chosen=config.is_chosen(entry.source),
        old=old,
        new=new,
        terms=[entry.printed[t] for t in dict.fromkeys(terms)],
        parts=terms,
        gaps=gaps,
        gone=sorted(re.sub(r"\b(iter|lambda)@", r"\1@N", g) for g in old.gaps.keys() - new.gaps.keys()),
        length=entry.length,
    )


def merged(changes):
    """One change for a source function: the worst, and of equally bad ones the one with the shortest formula."""

    def badness(change):
        growth = [-n for n in change.new.total] if change.level == "worse" else []
        return LEVELS.index(change.level), growth, change.length, change.line

    changes = sorted(changes, key=badness)
    first = changes[0]
    first.instances = len(changes)
    for change in changes[1:]:
        first.gaps = change.gaps | first.gaps
    return first


def find_same_change(changes):
    """A change shows in all callers. Find the smallest function that has it, which is most likely where it is made."""

    def unqualified(term):  # the caller has the function in front of a variable of what it calls
        parts = Counter()
        for f in term.factors:
            parts[re.sub(r"(?:\boperator\W{1,3}|[~\w@]+)::", "", f.symbol)] += f.exponent
        return parts

    parts = [(c, [unqualified(t) for t in c.parts]) for c in changes]
    by_length = sorted(parts, key=lambda p: p[0].length)
    for change, terms in parts:
        if change.level == "terms":
            continue
        for other, other_terms in by_length:
            if change.level == "worse":
                same = other.level == "worse" and any(a <= b for a in other_terms for b in terms)
            else:
                same = bool(other.gaps.keys() & change.gaps.keys())
            if same or other is change:
                change.same_change = other if other is not change else None
                break


@dataclass
class Report:
    problems: list = field(default_factory=list)  # why the results cannot be compared, or not completely
    notes: list = field(default_factory=list)
    changes: list = field(default_factory=list)
    checked: int = 0  # chosen functions that both results have
    new: int = 0
    removed: int = 0

    def alarms(self, level):
        return [c for c in self.changes if c.is_alarm and c.level == level]

    def exit_status(self, yellow_passes):
        if self.problems:
            return 2
        return int(bool(self.alarms("worse") or (self.alarms("unknown") and not yellow_passes)))


def compare(old, new, config):
    report = Report()
    for name, result in (("old", old), ("new", new)):
        if result.compile_errors:
            report.problems.append(f"the {name} version has compile errors, so functions and costs can be missing")
        elif result.compile_errors is None:
            report.notes.append(f"the {name} result does not say whether the code compiled")
        for source in sorted(set(result.unreadable)):
            where = report.problems if config.is_chosen(source) else report.notes
            where.append(f"a formula of {source} in the {name} result is not understood, and not compared")

    before, after = defaultdict(list), defaultdict(list)
    for functions, result in ((before, old), (after, new)):
        for entry in result.entries:
            functions[entry.source].append(entry)
    both = before.keys() & after.keys()
    report.new, report.removed = len(after.keys() - both), len(before.keys() - both)
    if 2 * len(both) < max(len(before), len(after)):
        report.problems.append(
            f"only {len(both)} functions are in both results, of {len(before)} old and {len(after)} new ones"
        )

    # a name that has disappeared must not end the check
    for pattern in config.functions or []:
        lost = sorted(s for s in before.keys() - after.keys() if matches(pattern, s))
        for source in lost:
            last = source.rpartition("::")[2]
            alike = sorted(s for s in after.keys() - before.keys() if s.rpartition("::")[2] == last)[:3]
            hint = f". New with the same last name: {', '.join(alike)}" if alike else ""
            report.problems.append(f"the chosen function {source} does not exist any more{hint}")
        if not lost and not any(matches(pattern, s) for s in after):
            report.problems.append(f"no function has the chosen name {pattern} (written without template arguments)")

    uncertain = []
    for source in sorted(both):
        chosen = config.is_chosen(source)
        report.checked += chosen
        pairs = match(before[source], after[source])
        if changes := [c for a, b, _ in pairs if (c := difference(a, b, config))]:
            report.changes.append(merged(changes))
        if not all(certain for _, _, certain in pairs):
            uncertain.append((source, chosen))
    for source in after.keys() - both if config.functions else ():
        if config.is_chosen(source):
            report.notes.append(f"the chosen function {source} is new, so there is nothing to compare it with")
    for source in [s for s, chosen in uncertain if chosen and config.functions]:
        report.notes.append(
            f"{source} has {len(before[source])} old and {len(after[source])} new overloads or instances: "
            "those without a counterpart are compared with the most expensive old one"
        )
    if others := sum(not (chosen and config.functions) for _, chosen in uncertain):
        report.notes.append(
            f"{others} {'other ' if config.functions else ''}functions have overloads or instances without a "
            "counterpart, compared with the most expensive old one"
        )
    find_same_change(report.changes)
    report.changes.sort(key=lambda c: (not c.is_alarm, LEVELS.index(c.level), not c.chosen, c.length, c.function))
    return report


# --- output


def describe(cost, other):
    at_least = "at least " if cost.incomplete else ""
    name = class_name(cost.known)
    # the class does not show everything: `polynomial`, or loops of which the size is not known
    if name == class_name(other.known):
        name += f" of degree {cost.total[0]}" + (f" with {cost.total[1]} logarithms" if cost.total[1] else "")
    return at_least + name


def shorten(items):
    return items if len(items) <= 4 else [*items[:3], f"and {len(items) - 3} more"]


def as_text(report, yellow_passes, show_all):
    worse, unknown = report.alarms("worse"), report.alarms("unknown")
    status = report.exit_status(yellow_passes)
    head = {0: "OK", 1: "WORSE" if worse else "CHECK", 2: "NOT COMPARABLE"}[status]
    counts = f"{report.checked} functions compared, {len(worse)} worse, {len(unknown)} with a new unknown cost"
    lines = [f"{head}  {counts} ({report.new} functions are new, {report.removed} are gone)"]
    lines += [f"PROBLEM  {p}" for p in report.problems]

    def add(change):
        shift = ""
        if change.level == "worse":
            shift = f"  {describe(change.old, change.new)} -> {describe(change.new, change.old)}"
        times = f"  ({change.instances} instances)" if change.instances > 1 else ""
        label = COLORS[change.level] if change.is_alarm else "     -"
        lines.append(f"{label:<8}{change.function}  {change.place()}{shift}{times}")
        lines.extend(f"          new: {term}" for term in shorten(change.terms))
        for why in ("new", "more often"):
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


def as_markdown(report, yellow_passes, show_all):
    # in a code block, nothing in a name is a link or a mention
    return "```text\n" + as_text(report, yellow_passes, show_all).replace("```", "'''") + "\n```"


def as_json(report, yellow_passes, _):
    def change(c):
        return {
            "function": c.function,
            "file": c.file,
            "line": c.line,
            "change": c.level,
            "chosen": c.chosen,
            "old_class": class_name(c.old.known),
            "new_class": class_name(c.new.known),
            "old_degree": c.old.total[0],
            "new_degree": c.new.total[0],
            "new_terms": c.terms,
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


def main(arguments=None):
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
        config = read_config(options.config) if options.config else Config()
        report = compare(read_result(options.old), read_result(options.new), config)
    except NotComparable as error:
        report = Report(problems=[str(error)])
    except Exception as error:  # Python would exit with 1, which means worse
        report = Report(problems=[f"internal error: {error!r}"])
    print(FORMATS[options.format](report, options.yellow_passes, options.all))
    return report.exit_status(options.yellow_passes)


if __name__ == "__main__":
    sys.exit(main())
