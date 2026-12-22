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
import re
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


def terms_of(big_o):
    """The terms as the tool gives them. This only understands the simple formulas of these tests, in which `iter@3$b`
    is the loop at line 3 of another file `b`."""
    kinds = {"count(": "count", "total(": "total", "max(": "max", "depth(": "depth", "iter@": "iterations"}
    kinds["unknown("] = "unknown"
    terms = []
    for term in big_o[2:-1].split(" + "):
        terms.append([])
        for factor in term.split("*") if term != "1" else ():
            symbol, _, exponent = factor.partition("^")
            log = symbol.startswith("log(")
            symbol = symbol[4:-1] if log else symbol
            kind = next((k for prefix, k in kinds.items() if symbol.startswith(prefix)), "plain")
            symbol, _, where = symbol.partition("$")
            place = None
            if kind in ("depth", "iterations") or "@" in symbol:
                line = re.search(r"\d+$|\d+(?=\W)", symbol) if "@" in symbol else None
                place = f"/src/{where.rstrip(')') or 'a'}.cpp:{line[0] if line else 1}:1"
                symbol += ")" * (where.endswith(")"))
            factor = {"symbol": symbol, "kind": kind, "log": log, "exponent": int(exponent or 1), "place": place}
            terms[-1].append(factor)
    return terms


def entry(function, big_o, name_of_class, parameters="()", not_counted=(), recursive=False, **more):
    """An entry as csa-complexity prints it."""
    terms = terms_of(big_o)
    unknown = sorted({f["symbol"] for t in terms for f in t if f["kind"] in ("unknown", "iterations")})
    return {
        "function": function,
        "file": "/src/a.cpp",
        "line": 1,
        "cost": "7",
        "big_o": re.sub(r"\$\w+", "", big_o),
        "class": name_of_class,
        "recursive": recursive,
        "incomplete": bool(unknown or not_counted or recursive),
        "unknown": unknown,
        "not_counted": list(not_counted),
        "source": re.sub("<.*>", "", function),
        "parameters": parameters,
        "terms": terms,
        "all_code_analyzed": True,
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
        self.assert_levels(
            # around another loop: the class does not count it, the degree does
            (("O(n + iter@5)", "linear"), ("O(n*iter@5)", "linear"), "worse"),
            # the class goes up, although the loop may be the same one
            (("O(iter@5)", "constant"), ("O(n)", "linear"), "worse"),
            # a loop had a size that is known
            (("O(n)", "linear"), ("O(iter@5)", "constant"), "unknown"),
            # it only moved
            (("O(n*iter@5)", "linear"), ("O(n*iter@9)", "linear"), None),
            # it is repeated, while another term has this degree already
            (("O(n*m + iter@5)", "quadratic"), ("O(n*m + n*iter@5)", "quadratic"), "unknown"),
            (("O(n*m + n*iter@5)", "quadratic"), ("O(n*m + m*iter@5)", "quadratic"), "terms"),
            # one more
            (("O(n + iter@5)", "linear"), ("O(n + iter@6 + iter@9)", "linear"), "unknown"),
            (("O(n + iter@5 + iter@7)", "linear"), ("O(n + iter@6 + iter@9)", "linear"), None),
        )

    def test_sizes_are_compared_for_each_loop(self):
        def f(*terms):
            return (f"O({' + '.join(terms)})", "quadratic")

        self.assert_levels(
            # the second one is repeated, but the first one more often
            (f("n*m*iter@5", "iter@6"), f("n*m*iter@5", "n*iter@6"), "unknown"),
            (
                f("n*m*unknown(lambda@5)", "unknown(lambda@6)"),
                f("n*m*unknown(lambda@5)", "n*unknown(lambda@6)"),
                "unknown",
            ),
            (f("n*m", "n*depth(g)", "depth(g$b)"), f("n*m", "n*depth(g)", "log(n)*depth(g$b)"), "unknown"),
            # they change places, and one moves to another file
            (f("n*m*iter@5", "n*iter@6"), f("n*iter@5", "n*m*iter@6$b"), None),
            # one is gone, and so is the other
            (f("n*m*iter@5", "n*iter@6"), f("n*m*iter@5"), None),
            (f("n*m*iter@5", "iter@6"), f("n*m", "n*iter@6"), None),
            (f("n*m*k", "n*iter@5", "iter@6"), f("n*m*k", "n*m*iter@5"), "unknown"),
            # one loop in two terms is still one
            (f("n^2", "n*iter@5"), f("n^2", "n*iter@5", "m*iter@5"), "terms"),
        )

    def test_unknown(self):
        def f(*not_counted):
            return [entry("f", "O(n)", "linear", not_counted=not_counted)]

        copy = "std::vector::vector"
        self.assertEqual(self.level(f(), f(copy)), "unknown")
        self.assertIsNone(self.level(f(copy), f(copy)))
        self.assertIsNone(self.level(f(copy), f()))
        self.assertEqual(self.level(f(copy), f(copy, "std::format")), "unknown")

    def test_unknown_call_is_multiplied_by_more_sizes(self):
        self.assert_levels(
            (("O(n + unknown(g))", "linear"), ("O(n*unknown(g))", "linear"), "unknown"),
            (("O(n*unknown(g))", "linear"), ("O(m*unknown(g))", "linear"), None),
            # the most of all terms counts
            (("O(n*m + n*unknown(g))", "quadratic"), ("O(n*m*unknown(g) + unknown(g))", "quadratic"), "unknown"),
            (("O(n*m*unknown(g) + k*unknown(g))", "quadratic"), ("O(n*m*unknown(g))", "quadratic"), None),
            (("O(k*unknown(g) + n*m*unknown(g))", "quadratic"), ("O(n*m*unknown(g))", "quadratic"), None),
            # a size is more than a logarithm, and another unknown cost is not a size
            (("O(n*m + n*log(n)*unknown(g))", "quadratic"), ("O(n*m*unknown(g))", "quadratic"), "unknown"),
            (("O(n + log(n)*unknown(g))", "linear"), ("O(n*unknown(g))", "linear"), "unknown"),
            (("O(n + unknown(g)*unknown(h))", "linear"), ("O(n*unknown(g) + unknown(h))", "linear"), "unknown"),
            (("O(n*m*unknown(g))", "quadratic"), ("O(n*m + n*log(n)*unknown(g))", "quadratic"), "terms"),
        )

    def test_lambdas_of_unknown_cost_are_counted(self):
        def f(*lines):
            return [entry("f", "O(n + " + " + ".join(f"unknown({line})" for line in lines) + ")", "linear")]

        change = self.changes(f("lambda@7"), f("lambda@8", "lambda@9"))["f"]
        self.assertEqual(change["new_unknown"], {"unknown(lambda@8), unknown(lambda@9) (2 instead of 1)": "new"})
        self.assertEqual(change["new_terms"], ["unknown(lambda@8) or unknown(lambda@9)"])
        self.assertIsNone(self.level(f("lambda@7", "lambda@9"), f("lambda@8", "lambda@12")))
        # two of them can have the same line number, and one moves
        self.assertEqual(self.level(f("lambda@7"), f("lambda@7", "lambda@7$b")), "unknown")
        self.assertIsNone(self.level(f("lambda@7", "lambda@7$b"), f("lambda@7", "lambda@8$b")))
        change = self.changes(f("call@7"), f("call@7", "call@7$b"))["f"]
        names = "unknown(call@7) (a.cpp:7:1), unknown(call@7) (b.cpp:7:1)"
        self.assertEqual(change["new_unknown"], {f"{names} (2 instead of 1)": "new"})
        self.assertEqual(change["new_terms"], ["unknown(call@7)"])
        # there is no line to show for what is gone
        new = [entry("f", "O(n^2)", "quadratic")]
        self.assertEqual(self.changes(f("lambda@7"), new)["f"]["gone_unknown"], ["unknown(lambda@N)"])
        # a function without a readable name is called after its line as well
        self.assertIsNone(self.level(f("call@7"), f("call@8")))
        self.assertEqual(self.level(f("call@7"), f("call@7", "call@8")), "unknown")

    def test_recursion(self):
        # a recursive function costs more than its formula says, which can have the same degree
        old, new = entry("f", "O(n)", "linear"), entry("f", "O(n + depth(f))", "linear", recursive=True)
        self.assertEqual(self.level([old], [new]), "unknown")
        self.assertIsNone(self.level([new], [new]))
        self.assertEqual(self.level([old], [entry("f", "O(n)", "linear", recursive=True)]), "unknown")
        # it calls a function that is recursive
        self.assert_levels(
            (("O(n)", "linear"), ("O(n + depth(g))", "linear"), "unknown"),
            (("O(n*m + depth(g))", "quadratic"), ("O(n*m + n*depth(g))", "quadratic"), "unknown"),
            (("O(n*m + depth(g))", "quadratic"), ("O(n*k + depth(g))", "quadratic"), None),
        )

    def test_harmless(self):
        old = [entry("f", "O(n)", "linear")]
        new = [entry("f", "O(n*unknown(lib::log))", "linear", not_counted=["std::format"])]
        config = 'functions = ["f"]\n[harmless]\n"std::format" = "text of errors"\n'
        self.assertEqual(self.changes(old, new, config)["f"]["new_unknown"], {"unknown(lib::log)": "new"})
        self.assertEqual(self.level(old, new, config + '"lib::*" = "constant"\n'), "terms")
        # even then, another function is another term
        old_log = [entry("f", "O(n*unknown(lib::write))", "linear")]
        self.assertEqual(self.level(old_log, new, config + '"lib::*" = "constant"\n'), "terms")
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

    def test_a_size_is_not_another_name_for_a_logarithm(self):
        old = [entry("f", "O(n^3 + log(a)*b)", "cubic")]
        self.assertEqual(self.level(old, [entry("f", "O(n^3 + x*y)", "cubic")]), "terms")
        self.assertIsNone(self.level(old, [entry("f", "O(n^3 + log(x)*y)", "cubic")]))

    def test_ignored(self):
        def f(directory, line):
            place = {"line": line, "file": f"{directory}/a.cpp"}
            name, parameters = f"f<(lambda at b.hpp:{line}:4)>", f"((lambda at b.hpp:{line}:4) &)"
            return [entry(name, f"O(n*unknown(lambda@{line}))", "linear", parameters, **place)]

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
        old, new = [entry("f", "O(unknown(quick))", "constant")], [entry("f", "O(unknown(slow))", "constant")]
        change = self.changes(old, new)["f"]
        self.assertEqual((change["change"], change["gone_unknown"]), ("unknown", ["unknown(quick)"]))


class Matching(Case):
    constant = ("O(1)", "constant")
    linear = ("O(n)", "linear")
    quadratic = ("O(n^2)", "quadratic")

    def assert_note(self, old, new, *texts):
        _, printed = self.run_main(old, new, config='functions = ["f"]')
        for text in texts:
            self.assertIn(text, printed)
        if not texts:
            self.assertNotIn("Note", printed)

    def test_instances_are_compared_one_by_one(self):
        l, q = self.linear, self.quadratic
        old = [entry("f<int>", *l), entry("f<long>", *q)]
        change = self.changes(old, [entry("f<int>", *q), entry("f<long>", *q)])["f"]
        self.assertEqual((change["change"], change["instances"]), ("worse", 1))  # the most expensive one is the same
        self.assertEqual(self.level(old, [entry("f<int>", *q), entry("f<long>", *l)]), "worse")  # they trade costs
        self.assertEqual(self.changes(old, list(reversed(old))), {})

    def test_overloads_are_told_apart_by_their_parameters(self):
        l, q = self.linear, self.quadratic
        old = [entry("f", *l, "(int)"), entry("f", *q, "(int) const")]
        self.assertEqual(self.level(old, [entry("f", *l, "(int) const"), entry("f", *q, "(int)")]), "worse")
        # they change places, and a size has another name
        size = entry("f", "O(size^2)", "quadratic", "(int) const")
        self.assertIsNone(self.level(old, [size, old[0]]))
        self.assert_note(old, [size, old[0]])

    def test_overload_with_other_parameters(self):
        l, q = self.linear, self.quadratic
        old = [entry("f", *l, "(int)"), entry("f", *q, "(char)")]
        new = [entry("f", *q, "(long)"), old[1]]
        self.assertEqual(self.level(old, new), "worse")
        self.assert_note(old, new, "1 with another name or other parameters, matched by cost")
        self.assertIsNone(self.level(old, [entry("f", *l, "(long)"), old[1]]))

    def test_number_of_overloads_changes(self):
        l, q, c = self.linear, self.quadratic, self.constant
        old = [entry("f", *l, "(int)"), entry("f", *q, "(char)")]
        self.assertIsNone(self.level(old, [*old, entry("f", *c, "(long)")]))
        # it is known which one is new, but not if that is a problem
        self.assertIsNone(self.level(old, [*old, entry("f", *q, "(long)")]))
        self.assertEqual(self.level(old[:1], [old[0], entry("f", *q, "(long)")]), "worse")
        self.assertEqual(self.level(old[:1], [entry("f", *q, "(int)"), entry("f", *l, "(long)")]), "worse")
        self.assert_note(old, [*old, entry("f", *c, "(long)")], "Note: f has 2 old and 3 new", "1 new without")

    def test_the_most_expensive_old_entry(self):
        # all that any of the old ones has, also what is not known: only `sort` is new
        old = [entry("f<int>", *self.linear, not_counted=["copy"]), entry("f<long>", *self.quadratic)]
        new = [*old, entry("f<char>", *self.quadratic, not_counted=["copy", "sort"])]
        self.assertEqual(self.changes(old, new)["f"]["new_unknown"], {"sort": "new"})
        self.assertIsNone(self.level(old, [*old, entry("f<char>", *self.linear, not_counted=["copy"])]))
        # also how many sizes each unknown cost is multiplied by
        old = [
            entry("f<int>", "O(n^2 + n*unknown(g) + iter@5)", "quadratic"),
            entry("f<long>", "O(n^2 + unknown(g) + n*iter@5 + iter@6)", "quadratic"),
        ]
        new = entry("f<char>", "O(n^2 + n*unknown(g) + n*iter@5 + iter@6)", "quadratic")
        self.assertIsNone(self.level(old, [*old, new]))
        new = entry("f<char>", "O(n^2 + n*unknown(g) + n*iter@5 + n*iter@6)", "quadratic")
        self.assertEqual(self.level(old, [*old, new]), "unknown")

    def test_what_is_gone_is_said(self):
        old = [entry("f<int>", *self.linear), entry("f<long>", *self.quadratic)]
        self.assertIsNone(self.level(old, old[:1]))
        self.assert_note(old, old[:1], "Note: f has 2 old and 1 new overloads or instances: 1 old without")
        self.assert_note(old, old)

    def test_entries_that_look_the_same_are_a_set(self):
        # of a header that several source files include, or for lambdas
        def f(line, cost):
            return entry(f"f<(lambda at a.cpp:{line}:1)>", *cost)

        l, q = self.linear, self.quadratic
        self.assertIsNone(self.level([f(5, l), f(8, q)], [f(6, l), f(9, q)]))
        self.assertIsNone(self.level([f(5, l), f(8, q)], [f(3, q), f(6, l), f(9, q)]))  # one more
        self.assertEqual(self.level([f(5, l), f(8, q)], [f(6, q), f(9, q)]), "worse")
        self.assertEqual(self.level([f(5, l), f(8, q)], [f(3, l), f(6, q), f(9, q)]), None)
        self.assertEqual(self.level([f(5, l), f(8, q)], [f(3, self.constant), f(6, q), f(9, q)]), "worse")

    def test_instance_for_a_lambda_that_moves(self):
        old, new = ([entry(f"f<(lambda at a.cpp:{place})>", *self.linear)] for place in ("3:5", "8:12"))
        self.assertIsNone(self.level(old, new))
        self.assert_note(old, new)

    def test_template_argument_with_another_name(self):
        l, q = self.linear, self.quadratic
        old = [entry("f<Sym>", *l), entry("f<Asym>", *q)]
        self.assertEqual(self.level(old, [entry("f<Symmetric>", *q), entry("f<Asym>", *q)]), "worse")
        self.assertIsNone(self.level(old, [entry("f<Symmetric>", *l), entry("f<Asym>", *q)]))

    def test_functions_with_one_name_in_two_files(self):
        def f(file, cost):
            return entry("f", *cost, file=file)

        l, q = self.linear, self.quadratic
        old = [f("/x/a.cpp", l), f("/x/b.cpp", q)]
        self.assertEqual(self.level(old, [f("/x/a.cpp", q), f("/x/b.cpp", l)]), "worse")
        self.assertIsNone(self.level(old, [f("/y/b.cpp", q), f("/y/a.cpp", l)]))
        # moved to another file
        moved = [f("/x/a.cpp", l), f("/x/c.cpp", q)]
        self.assertIsNone(self.level(old, moved))
        self.assert_note(old, moved)
        self.assertEqual(self.level(old[:1], [f("/x/c.cpp", q)]), "worse")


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

    def test_not_all_code_is_analyzed(self):
        partial = [self.good[0] | {"all_code_analyzed": False}]
        self.assert_problem(self.good, partial, "not all code of the new version was analyzed")
        self.assert_problem(partial, self.good, "not all code of the old version was analyzed")

    def test_result_of_an_older_version(self):
        for field in ("source", "parameters", "terms", "all_code_analyzed"):
            old = [{k: v for k, v in self.good[0].items() if k != field}]
            self.assert_problem(old, self.good, "not a result of this version of csa-complexity --json")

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
        # Python itself exits with 1
        for function in ("compare", "print"):
            errors = io.StringIO()
            with self.subTest(function), contextlib.redirect_stderr(errors):
                with unittest.mock.patch.object(compare, function, side_effect=IndexError, create=True):
                    self.assertEqual(self.run_main(self.good, self.good)[0], 2)
                self.assertIn("Traceback", errors.getvalue())

    def test_what_did_get_worse_is_still_reported(self):
        new = [entry("f", "O(n^2)", "quadratic", all_code_analyzed=False)]
        self.assert_problem(self.good, new, "RED     f")
        # also as JSON, and if a chosen name never existed
        config = 'functions = ["f", "nowhere"]'
        new = [entry("f", "O(n^2)", "quadratic")]
        status, printed = self.run_main(self.good, new, "--format=json", config=config)
        self.assertEqual((status, [c["function"] for c in json.loads(printed)["changes"]]), (2, ["f"]))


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
        # not one that only looks worse, because it is a new instance
        old[1], new[1:2] = entry("callee<int>", "O(n)", "linear"), [
            entry("callee<int>", "O(n)", "linear"),
            entry("callee<long>", "O(count(v)*n)", "quadratic"),
        ]
        changes = self.changes(old, new)
        self.assertEqual(changes["callee"]["change"], "worse")
        self.assertIsNone(changes["caller"]["same_change_in"])

    def test_smallest_function_with_the_same_unknown_cost(self):
        old = [
            entry("caller", "O(m*n)", "quadratic"),
            entry("callee", "O(n)", "linear"),
            entry("g", "O(1)", "constant"),
        ]
        new = [
            entry("caller", "O(m*n)", "quadratic", not_counted=["std::copy"]),
            entry("callee", "O(n)", "linear", not_counted=["std::copy"]),
            entry("g", "O(1)", "constant", not_counted=["std::move"]),
        ]
        changes = self.changes(old, new)
        self.assertEqual(changes["caller"]["same_change_in"], "callee a.cpp:1")
        self.assertIsNone(changes["callee"]["same_change_in"])

    def test_the_worst_instance_is_shown(self):
        old = [entry(f"f<{name}>", "O(n)", "linear") for name in ("int", "long", "char", "bool")]
        new = [
            entry("f<int>", "O(n)", "linear", not_counted=["std::copy"]),
            entry("f<long>", "O(n*size)", "quadratic"),
            entry("f<char>", "O(n*longer_name)", "quadratic"),
            entry("f<bool>", "O(n*size*another)", "cubic"),
        ]
        change = self.changes(old, new)["f"]
        self.assertEqual((change["new_class"], change["instances"]), ("cubic", 4))
        self.assertEqual(change["new_unknown"], {"std::copy": "new"})
        self.assertEqual(self.changes(old[:3], new[:3])["f"]["new_terms"], ["n*size"])

    def test_complete_report(self):
        old = [
            entry("lib::Pool<int>::fill", "O(1)", "constant"),
            entry("lib::Pool<long>::fill", "O(n)", "linear"),
            entry("lib::Pool<int>::operator<<", "O(n*unknown(lib::write))", "linear"),
            entry("solve", "O(a*b*c*d)", "polynomial"),
            entry("same", "O(1)", "constant"),
            entry("other", "O(n)", "linear"),
            entry("lib::start", "O(n*m*k)", "cubic"),
        ]
        new = [
            entry("lib::Pool<int>::fill", "O(1)", "constant", not_counted=["std::copy"], line=12),
            entry("lib::Pool<long>::fill", "O(n)", "linear", not_counted=["std::copy", "std::move"], line=12),
            entry(
                "lib::Pool<int>::operator<<",
                "O(n*m*unknown(lib::send))",
                "quadratic",
                not_counted=["std::copy"],
                line=20,
            ),
            entry("solve", "O(a*b*c*d*e)", "polynomial", line=30),
            entry("same", "O(1)", "constant"),
            entry("other", "O(n + m)", "linear"),
            entry("lib::Pool::fill_all", "O(n)", "linear"),
            entry("lib::start", "O(n*m*k)", "cubic", not_counted=["std::copy"], line=40),
        ]
        config = 'functions = ["lib::*", "solve", "same"]'
        self.assertEqual(self.run_main(old, new, config=config), (1, COMPLETE_REPORT))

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


COMPLETE_REPORT = """\
WORSE  5 functions compared, 2 worse, 2 with a new unknown cost (1 functions are new, 0 are gone)

RED     solve  a.cpp:30  polynomial of degree 4 -> polynomial of degree 5
          new: a*b*c*d*e

RED     lib::Pool::operator<<  a.cpp:20  at least linear -> at least quadratic
          new: n*m*unknown(lib::send)
          new, not counted or unknown: std::copy, unknown(lib::send)
          not there any more: unknown(lib::write)

YELLOW  lib::Pool::fill  a.cpp:12  (2 instances)
          new, not counted or unknown: std::copy, std::move

YELLOW  lib::start  a.cpp:40
          new, not counted or unknown: std::copy
          smallest function with the same change: lib::Pool::fill  a.cpp:12

New terms that do not raise the degree: 1
     -  other  a.cpp:1
          new: m

Note: the chosen function lib::Pool::fill_all is new, so there is nothing to compare it with
"""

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
    def analyze(self, *arguments, status=0):
        """what the tool prints about source files, or about a text"""
        if len(arguments) == 1 and isinstance(arguments[0], str):
            source = self.directory / "a.cpp"
            source.write_text(arguments[0], encoding="utf-8")
            arguments = (source,)
        command = [os.environ["CSA"], "--json", "--hide-diagnostics", *arguments, "--", "-std=c++23"]
        done = subprocess.run(command, capture_output=True, text=True, timeout=60)
        self.assertEqual(done.returncode, status, done.stderr)
        return done.stdout

    def compare_code(self, old, new, *options):
        """(exit status, what is printed) for two versions of a function `f`"""
        return self.run_main(self.analyze(old), self.analyze(new), *options, config='functions = ["f"]')

    def test_example(self):
        old, new = (self.analyze(HERE / version / "grid.cpp") for version in ("old", "new"))
        config = (HERE / "grid.toml").read_text(encoding="utf-8")
        status, printed = self.run_main(old, new, config=config)
        self.assertEqual(status, 1)
        self.assertEqual(printed, EXAMPLE)
        self.assertEqual(self.run_main(old, old, config=config)[0], 0)

    def test_file_that_is_missing(self):
        good = self.analyze("int f() { return 1; }")
        partial = self.analyze(self.directory / "a.cpp", self.directory / "missing.cpp", status=1)
        self.assertEqual(self.run_main(good, good)[0], 0)
        self.assertEqual(self.run_main(good, partial)[0], 2)

    def test_size_of_an_operator(self):
        # `operator*::n` is one size, so the old degree is 4
        product = """
            struct M { int x; };
            void read(int &);
            int operator*(M const &, M const &) {
                int n = 0;
                read(n);
                int s = 0;
                for (int i = 0; i < n; ++i) s += i;
                return s;
            }
            int f(M const &a, M const &b, int p, int q, int r, int t, int u) {
                int s = 0;
                for (int i = 0; i < p; ++i) for (int j = 0; j < q; ++j) for (int k = 0; k < r; ++k)
                    LOOPS;
                return s;
            }"""
        old = product.replace("LOOPS", "s += a * b")
        new = product.replace("LOOPS", "for (int l = 0; l < t; ++l) for (int m = 0; m < u; ++m) s += l")
        self.assertIn("operator*::n", self.analyze(old))
        status, printed = self.compare_code(old, new)
        self.assertEqual(status, 1)
        self.assertIn("RED     f  a.cpp:11", printed)
        self.assertEqual(self.compare_code(old, old)[0], 0)

    def test_bracket_in_a_template_argument(self):
        code = """
            template <unsigned N> struct Text {
                char c[N];
                constexpr Text(char const (&s)[N]) { for (unsigned i = 0; i < N; ++i) c[i] = s[i]; }
            };
            template <Text T> int f(int n) { return n; }
            template <> int f<"a<b">(int n) { int s = 0; for (int i = 0; i < n; ++i) s += MORE; return s; }
            int a() { return f<"a<b">(3) + f<"x>y">(4) + f<"ok">(5); }
            int twice(int n) { int s = 0; for (int i = 0; i < n; ++i) s += i; return s; }"""
        code = code.replace("template <unsigned", "int twice(int n);\n template <unsigned", 1)
        old, new = code.replace("MORE", "i"), code.replace("MORE", "twice(n)")
        status, printed = self.compare_code(old, new)
        self.assertEqual(status, 1)
        self.assertIn("RED     f  a.cpp:8", printed)
        self.assertEqual(self.compare_code(old, old)[0], 0)

    def test_two_loops_with_one_line_number(self):
        def header(name, start=""):
            return f"""{start}
                struct {name} {{ {name} *next; int x; }};
                inline int walk({name} *a) {{ int s = 0; while (a) {{ s += a->x; a = a->next; }} return s; }}"""

        def f(result, moved=""):
            (self.directory / "a.hpp").write_text(header("A"), encoding="utf-8")
            (self.directory / "b.hpp").write_text(header("B", moved), encoding="utf-8")
            return self.analyze(f"""
                #include "a.hpp"
                #include "b.hpp"
                int f(A *a, B *b) {{ return {result}; }}""")

        def compared(old, new):
            return self.run_main(old, new, config='functions = ["f"]')

        one, two, moved = f("walk(a)"), f("walk(a) + walk(b)"), f("walk(a) + walk(b)", "// moved\n")
        self.assertEqual(json.loads(one)[0]["big_o"], json.loads(two)[0]["big_o"])
        status, printed = compared(one, two)
        self.assertEqual(status, 1)
        self.assertIn("iter@3 (a.hpp:3:", printed)
        self.assertIn("(2 instead of 1)", printed)
        self.assertEqual([compared(two, moved)[0], compared(moved, two)[0]], [0, 0])
        # the same loop, along another path
        self.assertEqual(compared(one, f("walk(a) + walk(a->next)"))[0], 0)

    def test_two_lambdas_on_one_line(self):
        code = """
            #include <algorithm>
            #include <vector>
            void f(std::vector<int> &v, std::vector<int> const &w) {
                auto a = [&](int p, int q) { for (int y : w) p += y; return p < q; }; MORE
                std::sort(v.begin(), v.end(), a);
            }"""
        more = "auto b = [&](int p, int q) { for (int y : w) p -= y; return p < q; }; std::sort(v.begin(), v.end(), b);"
        one, two = code.replace("MORE", ""), code.replace("MORE", more)
        status, printed = self.compare_code(one, two)
        self.assertEqual(status, 1)
        self.assertIn("unknown(lambda@5) (a.cpp:5:", printed)
        self.assertEqual(self.compare_code(two, two.replace("; MORE", ";\n").replace("}; auto b", "};\n auto b"))[0], 0)

    def test_unknown_loop_that_is_repeated_next_to_a_deeper_one(self):
        code = """
            struct Node { Node *next; int x; };
            int f(Node *a, int n, int m) {
                int s = 0;
                for (int i = 0; i < n; ++i) for (int j = 0; j < m; ++j)
                    for (Node *p = a; p; p = p->next) s += p->x;
                MORE for (Node *q = a->next; q; q = q->next) s -= q->x;
                return s;
            }"""
        old, new = code.replace("MORE", ""), code.replace("MORE", "for (int i = 0; i < n; ++i)")
        status, printed = self.compare_code(old, new)
        self.assertEqual(status, 1)
        self.assertIn("multiplied by more sizes, not counted or unknown: iter@6, iter@7", printed)

    def test_second_lambda(self):
        code = """
            #include <algorithm>
            #include <vector>
            void f(std::vector<int> &v, std::vector<int> const &w) {
                auto once = [&](int a, int b) { int s = 0; for (int y : w) s += y; return a + s < b; };
                std::sort(v.begin(), v.end(), once);
                MORE
            }"""
        more = """auto twice = [&](int a, int b) { return once(a, b); };
                std::sort(v.begin(), v.end(), twice);"""
        status, printed = self.compare_code(code.replace("MORE", ""), code.replace("MORE", more))
        self.assertEqual(status, 1)
        self.assertIn("YELLOW  f", printed)
        self.assertIn("unknown(lambda@5), unknown(lambda@7) (2 instead of 1)", printed)
        self.assertEqual(self.compare_code(code.replace("MORE", ""), "// moved" + code.replace("MORE", ""))[0], 0)

    def test_reordered_overloads_and_a_renamed_size(self):
        loop = "for (int i = 0; i < n; ++i) "
        one = f"int f(int n) {{ int s = 0; {loop} s += i; return s; }}\n"
        two = f"int f(int n, long) {{ int s = 0; {loop} {loop.replace('i', 'j')} s += j; return s; }}\n"
        two = two.replace("jnt", "int")
        self.assertEqual(self.compare_code(one + two, re.sub(r"\bn\b", "size", two) + one)[0], 0)
        worse = one.replace(loop, loop + "for (int j = 0; j < n; ++j) ")
        self.assertEqual(self.compare_code(one + two, two + worse)[0], 1)

    def test_unknown_function_with_an_unreadable_name(self):
        code = """
            struct Table { void (*handlers[128])(int); };
            void f(Table &table, int n) { for (int i = 0; i < n; ++i) table.handlers['('](i); }"""
        self.assertIn("call@3", self.analyze(code))
        self.assertEqual(self.compare_code(code, "\n" + code)[0], 0)


if __name__ == "__main__":
    unittest.main()
