# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Tests of src/compare/compare.py: one made-up example per rule, and for each a control that must come out differently.

The last class runs csa-complexity itself, on tests/compare/old and new. It needs its path in the variable CSA.
"""

import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
import unittest.mock
from pathlib import Path

HERE = Path(__file__).parent
sys.path.insert(0, str(HERE.parents[1] / "src" / "compare"))

import compare

OTHERS = [("other", "O(1)", "constant"), ("another", "O(1)", "constant")]


def entry(
    function, big_o, name_of_class, line=1, file="/src/a.cpp", unknown=(), not_counted=(), recursive=False, **more
):
    """An entry as csa-complexity prints it. The class is written out, because the command checks it."""
    return {
        "function": function,
        "file": file,
        "line": line,
        "cost": "7",
        "big_o": big_o,
        "class": name_of_class,
        "recursive": recursive,
        "incomplete": bool(unknown or not_counted or recursive),
        "unknown": list(unknown),
        "not_counted": list(not_counted),
        "compile_errors": False,
    } | more


class Case(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)

    def write(self, name, content):
        path = self.directory / name
        path.write_text(content if isinstance(content, str) else json.dumps(content), encoding="utf-8")
        return str(path)

    def run_main(self, old, new, *options, config=None):
        """(exit status, what is printed)"""
        arguments = [self.write("old.json", old), self.write("new.json", new), *options]
        if config is not None:
            arguments += ["--config", self.write("config.toml", config)]
        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            status = compare.main(arguments)
        return status, printed.getvalue()

    def changes(self, old, new, config=None):
        """{function: change}. There are two functions more, that stay the same."""
        others = [entry(*o) for o in OTHERS]
        _, printed = self.run_main(old + others, new + others, "--format=json", config=config)
        report = json.loads(printed)
        self.assertEqual(report["problems"], [])
        return {c["function"]: c for c in report["changes"]}

    def level(self, old, new, config=None):
        """how `f` changed: worse, unknown, terms or None"""
        change = self.changes(old, new, config).get("f")
        return change and change["change"]


class Rules(Case):
    def assert_levels(self, *cases):
        for old, new, expected in cases:
            with self.subTest(old=old, new=new):
                self.assertEqual(self.level([entry("f", *old)], [entry("f", *new)]), expected)

    def test_worse(self):
        self.assert_levels(
            (("O(n)", "linear"), ("O(n^2)", "quadratic"), "worse"),
            (("O(n)", "linear"), ("O(n*m)", "quadratic"), "worse"),
            (("O(1)", "constant"), ("O(log(n))", "logarithmic"), "worse"),
            (("O(n)", "linear"), ("O(n*log(n))", "linearithmic"), "worse"),
            # the class stays the same, the degree does not
            (("O(a*b*c*d)", "polynomial"), ("O(a*b*c*d*e)", "polynomial"), "worse"),
            (("O(a*b*c*d)", "polynomial"), ("O(a*b*c*e)", "polynomial"), None),  # e can be another name of d
            # n^2 * log(n) is less than n^3
            (("O(n^3)", "cubic"), ("O(n^2*log(n))", "polynomial*log"), "terms"),
            # an old term covers the new one
            (("O(n^2)", "quadratic"), ("O(n)", "linear"), None),
            (("O(n^2)", "quadratic"), ("O(n + m)", "linear"), "terms"),
        )

    def test_loop_of_unknown_size(self):
        def f(big_o, name_of_class, loop):
            return [entry("f", big_o, name_of_class, unknown=[loop])]

        # around another loop: the class does not count it, the degree does
        old, new = f("O(n + iter@5)", "linear", "iter@5"), f("O(n*iter@5)", "linear", "iter@5")
        self.assertEqual(self.level(old, new), "worse")
        # it only moved
        self.assertIsNone(self.level(f("O(n*iter@5)", "linear", "iter@5"), f("O(n*iter@9)", "linear", "iter@9")))
        # the class goes up, although the loop may be the same one
        self.assertEqual(self.level(f("O(iter@5)", "constant", "iter@5"), [entry("f", "O(n)", "linear")]), "worse")
        # a loop had a size that is known
        self.assertEqual(self.level([entry("f", "O(n)", "linear")], f("O(iter@5)", "constant", "iter@5")), "unknown")

    def test_unknown(self):
        def f(**gaps):
            return [entry("f", "O(n)", "linear", **gaps)]

        copy = {"not_counted": ["std::vector::vector"]}
        self.assertEqual(self.level(f(), f(**copy)), "unknown")
        self.assertIsNone(self.level(f(**copy), f(**copy)))
        self.assertIsNone(self.level(f(**copy), f()))
        both = {"not_counted": ["std::vector::vector", "std::format"]}
        self.assertEqual(self.level(f(**copy), f(**both)), "unknown")

    def test_unknown_call_moves_into_a_loop(self):
        def f(big_o):
            return [entry("f", big_o, "linear", unknown=["unknown(g)"])]

        self.assertEqual(self.level(f("O(n + unknown(g))"), f("O(n*unknown(g))")), "unknown")
        self.assertIsNone(self.level(f("O(n*unknown(g))"), f("O(m*unknown(g))")))

    def test_recursion(self):
        # a recursive function costs more than its formula says, which can have the same degree
        old, new = entry("f", "O(n)", "linear"), entry("f", "O(n + depth(f))", "linear", recursive=True)
        self.assertEqual(self.level([old], [new]), "unknown")
        self.assertIsNone(self.level([new], [new]))
        self.assertEqual(self.level([old], [entry("f", "O(n)", "linear", recursive=True)]), "unknown")

    def test_harmless(self):
        old = [entry("f", "O(n)", "linear")]
        gaps = {"not_counted": ["std::format"], "unknown": ["unknown(lib::log)"]}
        new = [entry("f", "O(n*unknown(lib::log))", "linear", **gaps)]
        config = 'functions = ["f"]\n[harmless]\n"std::format" = "text of errors"\n'
        self.assertEqual(self.changes(old, new, config)["f"]["new_unknown"], {"unknown(lib::log)": "new"})
        self.assertEqual(self.level(old, new, config + '"lib::*" = "constant"\n'), "terms")
        # it is about the call, and not about the function that has it
        new = [entry("f", "O(n^2)", "quadratic", not_counted=["std::format"])]
        self.assertEqual(self.level(old, new, config), "worse")

    def test_terms_are_only_listed(self):
        old, new = [entry("f", "O(n)", "linear")], [entry("f", "O(m + n)", "linear")]
        self.assertEqual(self.changes(old, new)["f"]["new_terms"], ["m"])
        self.assertEqual(self.run_main(old, new)[0], 0)
        self.assertEqual(self.level(new, old), None)  # fewer terms

    def test_other_functions_are_only_listed(self):
        old, new = [entry("f", "O(n)", "linear"), entry("g", "O(n)", "linear")], [entry("f", "O(n^2)", "quadratic")]
        new.append(old[1])
        self.assertEqual(self.run_main(old, new, config='functions = ["f"]')[0], 1)
        status, printed = self.run_main(old, new, config='functions = ["g"]')
        self.assertEqual(status, 0)
        self.assertIn("Worse, but not chosen: 1\n     -  f  a.cpp:1", printed)

    def test_ignored(self):
        def f(directory, line):
            call = f"unknown(lambda@{line})"
            name = f"f<(lambda at {directory}/b.hpp:{line}:4)>"
            return [entry(name, f"O(n*{call})", "linear", line, f"{directory}/a.cpp", [call])]

        old, new = f("/old", 3), f("/new/x", 8)
        new[0]["cost"] = "9*n"  # a constant factor
        self.assertEqual(self.changes(old, new), {})
        # new and removed functions
        a, b = entry("a", "O(1)", "constant"), entry("b", "O(n^2)", "quadratic")
        self.assertEqual(self.changes([a], [b]), {})

    def test_renamed_sizes(self):
        def level(old, new):
            return self.level([entry("f", old, "quadratic")], [entry("f", new, "quadratic")])

        self.assertIsNone(level("O(count(v)*n)", "O(count(values)*n)"))
        self.assertIsNone(level("O(n^2 + m)", "O(size^2 + m)"))
        # sizes that were there, in another combination
        self.assertEqual(level("O(a*b + c)", "O(a*c + b)"), "terms")
        self.assertEqual(level("O(b*x + a)", "O(a*b)"), "terms")
        # a new size, and the ones of the term that is gone are still there
        self.assertEqual(level("O(a*b + a*c + b*c)", "O(a*c + a*z + b*c)"), "terms")
        # one term has another name, the other one is new
        self.assertEqual(level("O(n^2)", "O(size^2 + size*other)"), "terms")
        # another size of the same thing
        self.assertEqual(level("O(n*max(v))", "O(n*total(v))"), "terms")

    def test_unknown_with_another_name_is_new(self):
        old = [entry("f", "O(unknown(quick))", "constant", unknown=["unknown(quick)"])]
        new = [entry("f", "O(unknown(slow))", "constant", unknown=["unknown(slow)"])]
        change = self.changes(old, new)["f"]
        self.assertEqual((change["change"], change["gone_unknown"]), ("unknown", ["unknown(quick)"]))


class Matching(Case):
    linear = ("O(n)", "linear")
    quadratic = ("O(n^2)", "quadratic")

    def functions(self, *costs, name="f", **more):
        """overloads, one after the other in the source"""
        return [entry(name, *cost, line=10 * i, **more) for i, cost in enumerate(costs, 1)]

    def test_instances_are_compared_one_by_one(self):
        old = [entry("f<int>", *self.linear), entry("f<long>", *self.quadratic)]
        new = [entry("f<int>", *self.quadratic), entry("f<long>", *self.quadratic)]
        change = self.changes(old, new)["f"]  # the most expensive one is still the same
        self.assertEqual((change["change"], change["instances"]), ("worse", 1))
        self.assertEqual(self.changes(old, list(reversed(old))), {})

    def test_overloads_are_matched_in_order(self):
        l, q, one = self.linear, self.quadratic, ("O(m)", "linear")
        self.assertEqual(self.level(self.functions(l, q), self.functions(q, q)), "worse")
        # the first got worse and the second better: this looks like overloads that changed places, but for the `m`
        self.assertEqual(self.level(self.functions(l, q), self.functions(q, one)), "worse")
        self.assertIsNone(self.level(self.functions(l, q), self.functions(q, l)))

    def test_number_of_overloads_changes(self):
        l, q, c = self.linear, self.quadratic, ("O(1)", "constant")
        self.assertIsNone(self.level(self.functions(l, q), self.functions(c, l, q)))
        self.assertIsNone(self.level(self.functions(l, q), self.functions(q)))
        # it cannot be known if this is a new one, or the old one that got worse next to a new one
        self.assertEqual(self.level(self.functions(l), self.functions(l, q)), "worse")
        self.assertEqual(self.level(self.functions(l, q), self.functions(c, q, q)), "worse")
        old, new = self.functions(l), self.functions(l, l, q)
        _, printed = self.run_main(old, new, config='functions = ["f"]')
        self.assertIn("Note: f has 1 old and 3 new overloads or instances", printed)

    def test_entries_at_one_place_are_a_set(self):
        # of a header that several source files include, or for lambdas: the order says nothing
        l, q = entry("f", *self.linear), entry("f", *self.quadratic)
        self.assertIsNone(self.level([l, q, l], [q, l, l]))
        self.assertEqual(self.level([l, q, l], [q, l, q]), "worse")
        self.assertIsNone(self.level([l, q], [q, l, l]))  # one source file more

    def test_lambdas_are_told_apart_by_their_line(self):
        def f(line, cost):
            return entry(f"f<(lambda at a.cpp:{line}:1)>", *cost)

        l, q, m = self.linear, self.quadratic, ("O(m)", "linear")
        self.assertEqual(self.level([f(5, l), f(8, q)], [f(6, q), f(9, m)]), "worse")
        self.assertIsNone(self.level([f(5, l), f(8, q)], [f(6, l), f(9, q)]))

    def test_template_argument_with_another_name(self):
        l, q = self.linear, self.quadratic
        old = [entry("f<Sym>", *l), entry("f<Asym>", *q)]
        self.assertEqual(self.level(old, [entry("f<Symmetric>", *q), entry("f<Asym>", *q)]), "worse")
        self.assertIsNone(self.level(old, [entry("f<Symmetric>", *l), entry("f<Asym>", *q)]))
        # an instance more: worse only if none was as expensive
        self.assertIsNone(self.level(old, [*old, entry("f<Other>", *q)]))
        self.assertEqual(self.level(old[:1], [old[0], entry("f<Other>", *q)]), "worse")

    def test_functions_with_one_name_in_two_files(self):
        def f(file, cost, line=1):
            return entry("f", *cost, line, file)

        l, q, m = self.linear, self.quadratic, ("O(m)", "linear")
        old = [f("/x/a.cpp", l), f("/x/b.cpp", q)]
        self.assertEqual(self.level(old, [f("/x/a.cpp", q), f("/x/b.cpp", m)]), "worse")
        self.assertIsNone(self.level(old, [f("/y/a.cpp", l, 7), f("/y/b.cpp", q, 9)]))
        # moved to another file
        self.assertIsNone(self.level(old, [f("/x/a.cpp", l), f("/x/c.cpp", q)]))
        self.assertEqual(self.level(old[:1], [f("/x/c.cpp", q)]), "worse")

    def test_names(self):
        for name, expected in {
            "a::f": "a::f",
            "a::B<int, C<D>>::f<E>": "a::B::f",
            "f<(lambda at a.cpp:1:2)>": "f",
            "f<<A &, B>>": "f",
            "f<(a > b), '<', &A::operator->>::g": "f::g",
            "(anonymous namespace)::f<int>": "(anonymous namespace)::f",
            "A<B>::operator<": "A::operator<",
            "A<B>::operator<<int>": "A::operator<",
            "operator<<<char>": "operator<<",
            "A<B>::operator<=>": "A::operator<=>",
            "A<B>::operator->": "A::operator->",
            "A::operator[]": "A::operator[]",
        }.items():
            with self.subTest(name):
                self.assertEqual(compare.source_function(name), expected)

    def test_formulas(self):
        term = compare.parse_term("*it^2*count(a * b)*log(n)*x.f(...)")
        factors = [("*it", 2), ("count(a * b)", 1), ("log(n)", 1), ("x.f(...)", 1)]
        self.assertEqual([(f.symbol, f.exponent) for f in term.factors], factors)
        self.assertEqual(term.growth(), (4, 1))


class NotComparable(Case):
    good = [entry("f", "O(n)", "linear")]

    def assert_problem(self, old, new, text, **more):
        status, printed = self.run_main(old, new, **more)
        self.assertEqual(status, 2, printed)
        self.assertTrue(printed.startswith("NOT COMPARABLE"), printed)
        self.assertIn(text, printed)

    def test_control(self):
        status, printed = self.run_main(self.good, self.good, config='functions = ["f"]')
        self.assertEqual(status, 0)
        self.assertTrue(printed.startswith("OK  1 functions compared"), printed)

    def test_chosen_function_is_gone(self):
        old = [entry("a::f<int>", "O(1)", "constant"), *self.good]
        new = [entry("b::f<int>", "O(1)", "constant"), *self.good]
        for name in ("a::f", "a::*"):
            text = "a::f does not exist any more. New with the same last name: b::f"
            self.assert_problem(old, new, text, config=f'functions = ["{name}"]')
        self.assertEqual(self.run_main(old, new, config='functions = ["f"]')[0], 0)
        # also if another function still has the pattern
        self.assert_problem(old, new, "a::f does not exist any more", config='functions = ["*f"]')
        # once that is the old version as well, the name in the list is still wrong
        self.assert_problem(new, new, "no function has the chosen name a::f", config='functions = ["a::f"]')

    def test_compile_errors(self):
        bad = [self.good[0] | {"compile_errors": True}]
        self.assert_problem(self.good, bad, "the new version has compile errors")
        self.assert_problem(bad, self.good, "the old version has compile errors")
        # results of a version that did not say so
        silent = [{k: v for k, v in self.good[0].items() if k != "compile_errors"}]
        status, printed = self.run_main(self.good, silent)
        self.assertEqual(status, 0)
        self.assertIn("Note: the new result does not say whether the code compiled", printed)

    def test_very_different_number_of_functions(self):
        def functions(count):
            return [entry(f"f{i}", "O(1)", "constant") for i in range(count)]

        self.assert_problem(functions(10), functions(4), "only 4 functions are in both results, of 10 old and 4 new")
        self.assert_problem(functions(4), functions(10), "only 4 functions are in both results")
        self.assertEqual(self.run_main(functions(10), functions(5))[0], 0)

    def test_unreadable_result(self):
        self.assert_problem(self.good, "[", "cannot be read")
        self.assert_problem(self.good, [], "has no functions")
        self.assert_problem(self.good, {}, "has no functions")
        self.assert_problem(self.good, [{"function": "f"}], "entry 0 is not a result")
        self.assert_problem(self.good, [1], "entry 0 is not a result")
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(compare.main([str(self.directory / "missing"), str(self.directory / "missing")]), 2)

    def test_formula_that_is_not_understood(self):
        odd = [*self.good, entry("g", "O(n)", "cubic")]
        self.assert_problem(odd, odd, "a formula of g in the old result is not understood")
        status, printed = self.run_main(odd, odd, config='functions = ["f"]')
        self.assertEqual(status, 0)
        self.assertIn("Note: a formula of g in the new result is not understood", printed)

    def test_configuration(self):
        for config, text in {
            "functions = ": "cannot be read",
            'function = ["f"]': "unknown key function",
            "functions = []": "must be a list of names",
            'functions = "f"': "must be a list of names",
            '[harmless]\n"std::format" = ""': "<reason>",
            'harmless = ["std::format"]': "<reason>",
        }.items():
            with self.subTest(config):
                self.assert_problem(self.good, self.good, text, config=config)

    def test_an_error_in_the_command_is_not_worse(self):
        with unittest.mock.patch.object(compare, "compare", side_effect=IndexError):  # Python itself exits with 1
            self.assert_problem(self.good, self.good, "internal error: IndexError")

    def test_what_did_get_worse_is_still_reported(self):
        new = [entry("f", "O(n^2)", "quadratic", compile_errors=True)]
        self.assert_problem(self.good, new, "RED     f")


class Output(Case):
    def test_yellow(self):
        old, new = [entry("f", "O(1)", "constant")], [entry("f", "O(1)", "constant", not_counted=["std::copy"])]
        status, printed = self.run_main(old, new)
        self.assertEqual(status, 1)
        self.assertTrue(printed.startswith("CHECK"), printed)
        self.assertIn("YELLOW  f  a.cpp:1\n          new, not counted or unknown: std::copy", printed)
        self.assertEqual(self.run_main(old, new, "--yellow-passes")[0], 0)
        red = [entry("f", "O(n)", "linear")]
        self.assertEqual(self.run_main(old, red, "--yellow-passes")[0], 1)

    def test_smallest_function_with_the_same_change(self):
        old = [
            entry("caller", "O(m*n)", "quadratic"),
            entry("callee", "O(n)", "linear"),
            entry("alike", "O(k)", "linear"),
        ]
        new = [
            entry("caller", "O(count(callee::v)*m*n + n^2)", "cubic"),
            entry("callee", "O(count(v)*n)", "quadratic", line=30),
            entry("alike", "O(k^2)", "quadratic"),
        ]
        changes = self.changes(old, new)
        self.assertEqual(changes["caller"]["same_change_in"], "callee a.cpp:30")
        self.assertIsNone(changes["callee"]["same_change_in"])
        self.assertIsNone(changes["alike"]["same_change_in"])
        self.assertEqual(changes["caller"]["new_terms"], ["count(callee::v)*m*n"])  # only what makes it worse

    def test_names_cannot_control_the_output(self):
        old = [entry("f\x1b[2J", "O(1)", "constant")]
        new = [entry("f\x1b[2J", "O(n)", "linear"), entry("g```", "O(1)", "constant")]
        _, printed = self.run_main(old, new, "--format=markdown")
        self.assertNotIn("\x1b", printed)
        self.assertIn("f\\x1b[2J", printed)
        self.assertEqual(printed.count("```"), 2)

    def test_few_are_shown_unless_all_are_wanted(self):
        old = [entry(f"f{i}", "O(n)", "linear") for i in range(9)]
        new = [entry(f"f{i}", "O(m + n)", "linear") for i in range(9)]
        self.assertIn("and 4 more", self.run_main(old, new)[1])
        self.assertIn("f8", self.run_main(old, new, "--all")[1])


# the README has this too
EXAMPLE = """\
WORSE  3 functions compared, 1 worse, 1 with a new unknown cost (0 functions are new, 0 are gone)

RED     grid::solve  grid.cpp:24  linear -> quadratic
          new: count(loads)*count(voltage)

YELLOW  grid::report  grid.cpp:29
          new, not counted or unknown: std::vector::vector
"""


@unittest.skipUnless("CSA" in os.environ, "needs csa-complexity in CSA")
class WithTheTool(Case):
    def test_example(self):
        def analyze(version):
            source = HERE / version / "grid.cpp"
            command = [os.environ["CSA"], "--json", "--hide-diagnostics", source, "--", "-std=c++23"]
            return subprocess.run(command, capture_output=True, text=True, check=True, timeout=60).stdout

        old, new = analyze("old"), analyze("new")
        config = (HERE / "grid.toml").read_text(encoding="utf-8")
        status, printed = self.run_main(old, new, config=config)
        self.assertEqual(status, 1)
        self.assertEqual(printed, EXAMPLE)
        self.assertEqual(self.run_main(old, old, config=config)[0], 0)


if __name__ == "__main__":
    unittest.main()
