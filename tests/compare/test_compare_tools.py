# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Tests of src/compare/compare_tools.py, with made-up tools that print, crash or wait as the test says.

The last class runs csa-complexity itself. It needs its path in the variable CSA.
"""

import contextlib
import io
import json
import os
import re
import sys
import tempfile
import unittest
import unittest.mock
from pathlib import Path
from typing import TYPE_CHECKING, Any, ClassVar

sys.path.insert(0, str(Path(__file__).parents[2] / "src" / "compare"))

import compare_tools

if TYPE_CHECKING:
    from collections.abc import Sequence

# a made-up result, or what a made-up tool does. Any: the values are JSON of all types
type Json = dict[str, Any]
type Inputs = list[Json] | dict[str, Json]  # the results for one input, or what to do for each input

# the name of the last input decides what a made-up tool does; `calls` are the arguments that it got
FAKE = """#!{python}
import json, os, pathlib, sys, time
here = pathlib.Path(__file__)
arguments = sys.argv[1:]
with here.with_suffix(".calls").open("a") as calls:
    calls.write(json.dumps(arguments) + "\\n")
name = pathlib.Path(arguments[arguments.index("--") - 1]).stem
runs = here.with_suffix(".calls").read_text().count(name + ".cpp")
todo = json.loads(here.with_suffix(".json").read_text())[name]
time.sleep(todo.get("sleep", 0) + (todo.get("sleep more in run 1", 0) if runs == 1 else 0))
if todo.get("abort") or runs == todo.get("abort in run"):
    os.abort()
print(todo.get("says", ""), file=sys.stderr)
print(todo.get("prints") or json.dumps(todo["results"]))
sys.exit(todo.get("status", 0))
"""

SECTIONS = {
    "Crashes": "failed",
    "Results that disappeared": "gone",
    "Results that changed": "complete",
    "Results that lost": "lost",
    "Inputs": "slower",
    "Everything": "rest",
}


def entry(
    big_o: str = "O(n)", function: str = "f", line: int = 1, not_counted: Sequence[str] = (), **more: object
) -> Json:
    """A result as the tool prints it. This only understands the simple formulas of these tests."""
    terms = []
    for term in big_o[2:-1].split(" + "):
        terms.append([])
        for factor in term.split("*") if term != "1" else ():
            kind = "iterations" if "iter@" in factor else "unknown" if "unknown(" in factor else "plain"
            terms[-1].append({"symbol": factor, "kind": kind, "log": False, "exponent": 1, "place": None})
    unknown = sorted({f["symbol"] for t in terms for f in t if f["kind"] != "plain"})
    return {
        "function": function,
        "file": "/src/a.cpp",
        "line": line,
        "cost": big_o[2:-1],
        "big_o": big_o,
        "class": "constant" if big_o == "O(1)" else "linear",
        "recursive": False,
        "incomplete": bool(unknown or not_counted),
        "unknown": unknown,
        "not_counted": list(not_counted),
        "source": function,
        "parameters": "(int)",
        "terms": terms,
        "all_code_analyzed": True,
    } | more


class ToolsTest(unittest.TestCase):
    maxDiff = None

    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)
        self.summary = self.directory / "summary.md"

    def tool(self, name: str, todo: dict[str, Json]) -> str:
        path = self.directory / name
        path.with_suffix(".calls").unlink(missing_ok=True)
        path.write_text(FAKE.format(python=sys.executable), encoding="utf-8")
        path.chmod(0o755)
        path.with_suffix(".json").write_text(json.dumps(todo), encoding="utf-8")
        return str(path)

    def main(self, *arguments: object) -> tuple[int, str]:
        """(exit status, what is printed)"""
        with contextlib.redirect_stdout(io.StringIO()) as out, contextlib.redirect_stderr(io.StringIO()) as errors:
            status = compare_tools.main(["--summary", str(self.summary), *map(str, arguments)])
        self.errors = errors.getvalue()
        return status, out.getvalue()

    def compare(self, base: Inputs, new: Inputs, *options: str) -> tuple[int, str]:
        """Two tools: each is a list of results for one input, or what to do for each input."""
        base, new = (tool if isinstance(tool, dict) else {"a": {"results": tool}} for tool in (base, new))
        files = [self.directory / f"{name}.cpp" for name in base]
        for file in files:
            file.touch()
        return self.main(self.tool("base", base), self.tool("new", new), *files, *options)

    def counts(self, printed: str) -> dict[str, int]:
        """How many changes each section has, without the empty ones. The same in the log and in the summary."""
        found = [re.findall(r"^(\w+[^:\n]*): (\d+)$", printed, re.MULTILINE)]
        found.append(re.findall(r"^\| (\w+[^|]*) \| (\d+) \|$", self.summary.read_text(encoding="utf-8"), re.MULTILINE))
        log, summary = ({SECTIONS[k]: int(n) for t, n in f for k in SECTIONS if t.startswith(k)} for f in found)
        self.assertEqual(list(log), list(SECTIONS.values()))  # in this order
        self.assertEqual(log, summary)
        return {name: count for name, count in log.items() if count}


class ChangesTest(ToolsTest):
    def assert_section(self, old: list[Json], new: list[Json], expected: dict[str, int]) -> str:
        status, printed = self.compare(old, new)
        self.assertEqual(status, 0)
        self.assertEqual(self.counts(printed), expected, printed)
        return printed

    def test_nothing_changed(self) -> None:
        same = [entry(), entry("O(n*iter@3)", "g", 2, ["std::format"])]
        printed = self.assert_section(same, same, {})
        self.assertIn("with 2 results of the base. 2 did not change", printed)

    def test_result_that_disappeared(self) -> None:
        printed = self.assert_section([entry("O(1)"), entry("O(n)", "g", 7)], [entry("O(1)")], {"gone": 1})
        self.assertIn("a.cpp:7 g(int)", printed)
        # one that moved is not the same: the code is, so the line must be
        self.assert_section([entry()], [entry(line=2)], {"gone": 1, "rest": 1})
        self.assert_section([entry()], [entry(parameters="(long)")], {"gone": 1, "rest": 1})
        self.assert_section([entry()], [entry(file="/src/b.cpp")], {"gone": 1, "rest": 1})
        self.assert_section([entry()], [], {"gone": 1})

    def test_changed_and_complete(self) -> None:
        self.assert_section([entry("O(iter@3)")], [entry("O(1)")], {"complete": 1})
        self.assert_section([entry("O(n)")], [entry("O(1)")], {"complete": 1})
        self.assert_section([entry("O(1)", not_counted=["f"])], [entry("O(1)")], {"complete": 1})
        # not complete now
        self.assert_section([entry("O(1)")], [entry("O(iter@3)")], {"rest": 1})

    def test_lost_an_unknown(self) -> None:
        copy = ["std::vector::vector"]
        self.assert_section([entry("O(iter@3)", not_counted=copy)], [entry("O(1)", not_counted=copy)], {"lost": 1})
        self.assert_section([entry("O(unknown(g) + iter@3)")], [entry("O(iter@3)")], {"lost": 1})
        self.assert_section([entry(not_counted=["g", *copy])], [entry(not_counted=copy)], {"lost": 1})
        # one of two terms with it, and a recursion
        self.assert_section([entry("O(n*iter@3 + m*iter@3)")], [entry("O(n*iter@3)")], {"lost": 1})
        recursive: Json = {"recursive": True, "incomplete": True}
        self.assert_section([entry("O(n*iter@3)", **recursive)], [entry("O(n*iter@3)")], {"lost": 1})
        # the same loop, but fewer times, or another loop with the same name
        loop = {"symbol": "iter@3", "kind": "iterations", "log": False, "exponent": 1, "place": "/src/a.hpp:3:1"}
        for less in {**loop, "exponent": 2}, {**loop, "place": "/src/b.hpp:3:1"}:
            old, new = (entry("O(iter@3)", terms=[[factor]]) for factor in (less, loop))
            self.assert_section([old], [new], {"lost": 1})
        depth = {**loop, "symbol": "depth(g)", "kind": "depth"}
        old = entry(incomplete=True, terms=[[depth]], not_counted=["g"])
        self.assert_section([old], [entry(not_counted=["g"])], {"lost": 1})
        # in the cost, but covered by another term in the formula
        old = entry("O(n)", unknown=["iter@3"], incomplete=True, not_counted=["g"])
        self.assert_section([old], [entry("O(n)", not_counted=["g"])], {"lost": 1})
        # one more
        self.assert_section([entry("O(iter@3)")], [entry("O(iter@3 + iter@4)")], {"rest": 1})

    def test_what_was_lost_is_shown(self) -> None:
        old = entry("O(n*unknown(g))", recursive=True)
        printed = self.assert_section([old], [entry("O(m*unknown(g))")], {"lost": 1})
        self.assertIn("base: recursive: true\n", printed)
        self.assertIn("new: recursive: false", printed)

    def test_lower_while_it_stays_incomplete(self) -> None:
        for old, new in (
            ("O(n*m*iter@3)", "O(n*iter@3)"),
            ("O(n + m + iter@3)", "O(n + iter@3)"),
            ("O(n*m*iter@3)", "O(k*iter@3)"),  # another size, and a lower degree
        ):
            printed = self.assert_section([entry(old)], [entry(new)], {"rest": 1})
            self.assertIn("lower in", printed)
            self.assertIn("(1 are lower, but still incomplete)", printed)
            self.assertIn(old, printed)
            self.assertIn(new, printed)
            self.assertNotIn("lower in", self.assert_section([entry(new)], [entry(old)], {"rest": 1}))

    def test_lower_results_come_first(self) -> None:
        old = [entry("O(n*iter@3)", "f"), entry("O(n*m*iter@3)", "g")]
        new = [entry("O(n*m*iter@3)", "f"), entry("O(n*iter@3)", "g")]
        printed = self.assert_section(old, new, {"rest": 2})
        self.assertLess(printed.index("lower in"), printed.index("changed in"))

    def test_field_that_only_one_tool_prints(self) -> None:
        printed = self.assert_section([entry()], [entry(more=1)], {})
        self.assertIn("only one tool prints it: more.", printed)

    def test_any_other_field(self) -> None:
        """also what the class and the formula do not show"""
        printed = self.assert_section([entry(cost="n")], [entry(cost="n + 1")], {"complete": 1})
        self.assertIn("base: cost: n\n", printed)
        self.assertIn("new: cost: n + 1\n", printed + "\n")

    def test_results_with_the_same_key(self) -> None:
        """none is dropped, wherever it is"""
        a, b, c = entry("O(1)"), entry("O(n)"), entry("O(iter@3)")
        self.assert_section([a, b, c], [a, b, c], {})
        for left in [b, c], [a, c], [a, b]:
            printed = self.assert_section([a, b, c], left, {"gone": 1})
            self.assertIn("[one of 3 in the base and 2 now]", printed)
        self.assertIn("1 did not change", self.assert_section([a, a], [a], {"gone": 1}))
        self.assert_section([a], [a, a], {"rest": 1})
        # two that change places: one of them is lower now
        self.assert_section([a, b], [b, a], {"complete": 2})
        self.assert_section([a, b, c], [a, a], {"gone": 1, "complete": 1})

    def test_the_same_change_is_one_row(self) -> None:
        old = [entry("O(iter@3)", name, line) for line, name in enumerate("fgh")]
        new = [entry("O(1)", name, line) for line, name in enumerate("fgh")]
        printed = self.assert_section(old, new, {"complete": 3})
        self.assertEqual(printed.count("base: O(iter@3)"), 1)
        for where in "a.cpp:0 f(int)", "a.cpp:1 g(int)", "a.cpp:2 h(int)":
            self.assertIn(where, printed)
            self.assertIn(where, self.unescaped())
        # another change is another row
        printed = self.assert_section(old, [*new[:2], entry("O(n)", "h", 2)], {"complete": 3})
        self.assertEqual(printed.count("base: O(iter@3)"), 2)

    def unescaped(self) -> str:
        return re.sub(r"&#(\d+);", lambda m: chr(int(m[1])), self.summary.read_text(encoding="utf-8"))


class TwoInputsTest(ToolsTest):
    good: ClassVar = {"results": [entry()]}

    def assert_runs(self, base: Json, new: Json, status: int, *options: str) -> str:
        """next to an input that both can analyze"""
        got, printed = self.compare({"a": self.good, "b": base}, {"a": self.good, "b": new}, *options)
        self.assertEqual(got, status, printed)
        return printed


class RunTest(TwoInputsTest):
    def test_crash(self) -> None:
        crash = {"abort": True}
        printed = self.assert_runs(self.good, crash, 1)
        self.assertEqual(self.counts(printed), {"failed": 1})
        self.assertIn("new: crashes with SIGABRT", printed)
        self.assertIn("ONLY THE NEW TOOL FAILS", printed)
        # shown, but not because of the change
        for base, new in (crash, crash), (crash, self.good):
            printed = self.assert_runs(base, new, 0)
            self.assertEqual(self.counts(printed), {"failed": 1})
            self.assertIn("1 of 2 inputs compared", printed)

    def test_input_without_results(self) -> None:
        nothing = {"results": []}
        self.assertIn("b.cpp: no results", self.assert_runs(nothing, nothing, 0))
        self.assertNotIn("no results", self.assert_runs(self.good, self.good, 0))

    def test_no_result(self) -> None:
        for bad, why in (
            ({"status": 1, "says": "csa-complexity: stopped", "results": []}, "exit status 1: csa-complexity: stopped"),
            ({"prints": "[", "results": []}, "something else than results"),
            ({"prints": '{"a": 1}', "results": []}, "something else than results"),
            ({"results": [{"function": "f"}]}, "results without all_code_analyzed, big_o"),
        ):
            self.assertIn(why, self.assert_runs(self.good, bad, 1))

    def test_compile_errors(self) -> None:
        errors = self.good | {"says": "csa-complexity: compile errors, so results can be missing: b.cpp"}
        printed = self.assert_runs(self.good, errors, 0)
        self.assertEqual(self.counts(printed), {"failed": 1})
        self.assertIn("new: compile errors", printed)
        printed = self.assert_runs(errors, errors, 0)
        self.assertEqual(self.counts(printed), {})
        self.assertIn("The same with both tools:", printed)

    def test_code_that_is_not_analyzed(self) -> None:
        """also if the tool does not say so in a message"""
        partial = {"results": [entry(all_code_analyzed=False)]}
        self.assertIn("new: not all code is analyzed", self.assert_runs(self.good, partial, 0))
        flags = {"says": "csa-complexity: ignored compiler flags"}
        self.assertIn("new: not all code is analyzed", self.assert_runs(self.good | flags, partial | flags, 0))

    def test_error_in_the_script(self) -> None:
        with unittest.mock.patch.object(compare_tools, "matched", side_effect=RuntimeError("wrong")):
            self.assertEqual(self.compare([entry()], [entry()])[0], 2)
        self.assertIn("RuntimeError: wrong", self.errors)

    def test_nothing_compared(self) -> None:
        """must not look like a comparison without changes"""
        crash, nothing = {"a": {"abort": True}}, {"a": {"results": []}}
        self.assertEqual(self.compare(crash, crash)[0], 2)
        self.assertEqual(self.compare(nothing, nothing)[0], 2)
        self.assertIn("NOTHING WAS COMPARED", self.summary.read_text(encoding="utf-8"))
        tool = self.tool("base", {"a": self.good})
        empty = self.directory / "empty"
        empty.mkdir()
        self.assertEqual(self.main(tool, tool, empty)[0], 2)
        self.assertEqual(self.main(tool, tool, self.directory / "missing.cpp")[0], 2)
        self.assertEqual(self.main(tool, self.directory / "missing", self.directory / "a.cpp")[0], 2)
        self.assertEqual(self.main(tool, tool, self.directory / "a.cpp")[0], 0)

    def test_arguments(self) -> None:
        file = self.directory / "a.cpp"
        file.write_text("// OPTION: partitioned=$(x)\n// OPTION: path-filter=/include/\n", encoding="utf-8")
        tools = [self.tool(name, {"a": self.good}) for name in ("base", "new")]
        self.assertEqual(self.main(*tools, self.directory, "--option=--bound=n=m", "--", "-std=c++20")[0], 0)
        first = ["--json", "--hide-diagnostics", "--bound=n=m"]
        last = [str(file), "--", "-std=c++20"]
        own = ["--partitioned=$(x)", "--path-filter=/include/"]
        for tool in tools:
            calls = Path(tool).with_suffix(".calls").read_text(encoding="utf-8").splitlines()
            self.assertCountEqual(map(json.loads, calls), [[*first, *last], [*first, *own, *last]])

    def test_other_source_and_database(self) -> None:
        file = self.directory / "a.cpp"
        file.write_text("// OPTION: source=b.cpp\n", encoding="utf-8")
        tools = [self.tool(name, {"a": self.good, "b": self.good}) for name in ("base", "new")]

        def last_call() -> list[str]:
            return json.loads(Path(tools[1]).with_suffix(".calls").read_text(encoding="utf-8").splitlines()[-1])

        self.assertEqual(self.main(*tools, file, "--jobs", "1")[0], 0)
        self.assertEqual(last_call()[2:], [str(file), str(self.directory / "b.cpp"), "--", "-std=c++23"])
        with unittest.mock.patch.object(
            compare_tools, "compare", side_effect=compare_tools.NotComparedError("")
        ) as compare:
            self.main("-p", self.directory, *tools, file)
        self.assertEqual(compare.call_args.args[1][0].arguments, (str(file), "-p", str(self.directory)))
        with self.assertRaises(SystemExit):
            self.main("-p", self.directory, *tools, file, "--", "-DX")


# The next three classes take the most time. ctest runs each apart, see tests/CMakeLists.txt.


class SlowerTest(TwoInputsTest):
    def test_slower(self) -> None:
        slow = self.good | {"sleep": 1}
        self.assertEqual(self.counts(self.assert_runs(self.good, slow, 0)), {"slower": 1})
        self.assertEqual(self.counts(self.assert_runs(slow, slow, 0)), {})
        self.assertEqual(self.counts(self.assert_runs(slow, self.good, 0)), {})


class NoiseTest(TwoInputsTest):
    def test_slower_than_a_base_that_was_slow_once(self) -> None:
        """noise in the base must not hide it. The control is noise in the new tool, which is no slowdown"""
        once = self.good | {"sleep more in run 1": 1.5}
        slow = self.good | {"sleep": 1.5}
        self.assertEqual(self.counts(self.assert_runs(once, slow, 0)), {"slower": 1})
        self.assertEqual(self.counts(self.assert_runs(self.good, once, 0)), {})


class TimeLimitTest(TwoInputsTest):
    def test_time_limit(self) -> None:
        slow = self.good | {"sleep": 30}
        printed = self.assert_runs(self.good, slow, 1, "--timeout", "1.5")
        self.assertIn("new: exceeds the time limit of 1.5 s", printed)
        self.assert_runs(slow, slow, 0, "--timeout", "1.5")

    def test_crash_where_the_base_rejects_the_input(self) -> None:
        """such as a test case for a new option"""
        rejects, crash, slow = {"status": 2, "results": []}, {"abort": True}, self.good | {"sleep": 30}
        for new, status in (crash, 1), (slow, 1), (rejects, 0), (self.good, 0):
            printed = self.assert_runs(rejects, new, status, "--timeout", "1.5")
            self.assertEqual("ONLY THE NEW TOOL FAILS" in printed, status == 1)
        self.assert_runs(crash, rejects, 0)

    def test_crash_when_it_is_measured_again(self) -> None:
        self.assert_runs(self.good, self.good | {"sleep": 1, "abort in run": 2}, 1)


class SummaryTest(ToolsTest):
    def test_text_from_the_code_is_only_text(self) -> None:
        name = "f|</code></details><img src=x>[a](https://b.c)`@x*\x1b[2J"
        status, printed = self.compare([entry(function=name)], [entry("O(1)", function=name)])
        self.assertEqual(status, 0)
        self.assertNotIn("\x1b", printed)
        row = next(r for r in self.summary.read_text(encoding="utf-8").splitlines() if "a&#46;cpp&#58;1" in r)
        self.assertEqual(row.count("|"), 4)
        self.assertEqual(set(re.findall(r"<[^>]*>", row)), {"<b>", "</b>", "<br>", "<code>", "</code>"})
        for special in "[]`@*\x1b":
            self.assertNotIn(special, row)

    def test_size_limit(self) -> None:
        """GitHub shows nothing of a summary of more than 1 MiB. The log has everything."""
        numbers = range(6000)
        old = [entry(f"O(iter@{n})", f"f{n}", n) for n in numbers]
        new = [entry(f"O(iter@{n} + iter@{n + 1})", f"f{n}", n) for n in numbers]
        status, printed = self.compare(old, [entry("O(1)", "f0", 0), *new[1:]])
        self.assertEqual(status, 0)
        self.assertEqual(self.counts(printed), {"complete": 1, "rest": 5999})
        summary = self.summary.read_text(encoding="utf-8")
        self.assertLess(900_000, len(summary.encode()))
        self.assertLess(len(summary.encode()), 2**20)
        shown = summary.count("changed in")
        self.assertIn(f"**{5999 - shown} more do not fit here", summary)
        self.assertTrue(summary.endswith("</details>\n"))
        self.assertEqual(printed.count("changed in"), 5999)

    def test_long_formulas_show_where_they_differ(self) -> None:
        names = [f"name_{n}" for n in range(100)]
        formulas = [f"O({' + '.join([*names, last])})" for last in ("before", "after")]
        self.compare([entry(formulas[0])], [entry(formulas[1])])
        summary = self.summary.read_text(encoding="utf-8")
        self.assertIn("before", summary)
        self.assertIn("after", summary)
        self.assertNotIn("name&#95;50", summary)


@unittest.skipUnless("CSA" in os.environ, "CSA is not set")
class CsaTest(ToolsTest):
    def test_real_tool(self) -> None:
        tool = os.environ["CSA"]
        file = self.directory / "a.cpp"
        file.write_text(
            """void g(); void h();
            void f(int n) { for (int i = 0; i < n; ++i) g(); }
            void k(int n) { for (int i = 0; i < n; ++i) h(); }""",
            encoding="utf-8",
        )
        status, printed = self.main("--timeout", "60", tool, tool, file)
        self.assertEqual((status, self.counts(printed)), (0, {}))
        self.assertIn("with 2 results of the base", printed)
        # a tool that takes a function of unknown cost for constant
        wrong = self.directory / "wrong"
        wrong.write_text('#!/bin/sh\nexec "$CSA" "--bound=unknown(g)=1" "$@"\n', encoding="utf-8")
        wrong.chmod(0o755)
        status, printed = self.main("--timeout", "60", tool, wrong, file)
        self.assertEqual((status, self.counts(printed)), (0, {"complete": 1}))
        self.assertIn("a.cpp:2 f(int)\n    base: at least linear\n    base: O(n*unknown(g))", printed)


if __name__ == "__main__":
    if sys.argv[1:2] == ["--without"]:  # all classes but these
        classes = {name: value for name, value in globals().items() if isinstance(value, type)}
        tests = [name for name, value in classes.items() if issubclass(value, unittest.TestCase)]
        sys.argv[1:] = [name for name in tests if name not in sys.argv[2:]]
    unittest.main()
