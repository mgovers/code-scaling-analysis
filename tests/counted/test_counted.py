# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Checks that the counted steps of the functions in a test case do not grow faster than csa-complexity predicts.

It needs the paths of csa-complexity and count_steps in the variables CSA and COUNT_STEPS. The target `counted_tests`
sets them. This can show that a prediction is too low, but not that one is right: another input can take more steps.
"""

import json
import math
import os
import subprocess
import unittest
from pathlib import Path
from typing import Any

# Any: JSON with numbers, names and flags, which are read by their names
type Factor = dict[str, Any]  # of a term of a prediction
type Run = dict[str, Any]  # a line of count_steps
type Result = dict[str, Any]  # an entry of the JSON output

CASE = Path(__file__).parents[1] / "cases" / "loop_spellings" / "loop_spellings.cpp"

# What each symbol of a prediction stands for in the inputs of count_steps.cpp, worked out by hand. A symbol that is not
# here is an error. A single `end` or offset stands for the largest one, which is the number of entries.
SIZES = {
    "n": "rows",
    "count(rows)": "rows",
    "count(views::iota(...))": "rows",
    "count(row)": "longest",
    "count(rows[...])": "longest",
    "count(values)": "entries",
    "end": "entries",
    "offsets[...]": "entries",
    "total(all.subspan(...))": "entries",
    "total(offsets.at(...))": "entries",
    "total(offsets[...])": "entries",
    "total(rows)": "entries",
    "total(rows[...])": "entries",
    "total(views::iota(...))": "entries",
}

# The tool says that these results are incomplete, so there is no bound to compare with.
INCOMPLETE = {"ex::offsets_pointer", "ex::offsets_pairwise", "ex::rows_join"}

# How much steps / prediction may grow from its lowest value to the largest size. It is not exactly constant, because a
# row and an entry take different numbers of steps. Without a factor log(n) it would grow by 2.4, without n by 128.
MAX_GROWTH = 1.5

ROWS, TOTAL, ROW = (
    [{"symbol": symbol, "log": False, "exponent": 1}] for symbol in ("count(rows)", "total(rows)", "count(row)")
)


def predicted(terms: list[list[Factor]], run: Run) -> float:
    """The value of a prediction, as the terms in the JSON output, for the sizes of a run."""

    def value(factor: Factor) -> float:
        size = run[SIZES[factor["symbol"]]]
        return (math.log2(size) if factor["log"] else size) ** factor["exponent"]

    return sum(math.prod(value(factor) for factor in term) for term in terms)


def growth(terms: list[list[Factor]], runs: list[Run]) -> float:
    """How much steps / prediction grows, for the shape of the input where it grows most."""
    shapes = {}
    for run in runs:
        shapes.setdefault(run["shape"], []).append(run)
    if not shapes:
        raise ValueError("no runs")
    worst = 0
    for shape, group in shapes.items():
        group.sort(key=lambda run: run["rows"] + run["entries"])
        smallest, largest = (run["rows"] + run["entries"] for run in (group[0], group[-1]))
        if len(group) < 5 or largest < 100 * smallest:
            raise ValueError(f"{shape}: too few sizes")
        # every value is 1, so `sum` is the number of entries that the function visited
        if any(not 0 < run["sum"] <= run["steps"] for run in group):
            raise ValueError(f"{shape}: steps were not counted")
        ratios = [run["steps"] / predicted(terms, run) for run in group]
        worst = max(worst, ratios[-1] / min(ratios))
    return worst


def output(*command: str) -> str:
    return subprocess.run(command, check=True, stdout=subprocess.PIPE, text=True, timeout=60).stdout


class CountedTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.results = json.loads(output(os.environ["CSA"], "--json", str(CASE), "--", "-std=c++23"))
        cls.runs = {}
        for line in output(os.environ["COUNT_STEPS"]).splitlines():
            run = json.loads(line)
            cls.runs.setdefault(run["function"], []).append(run)
        cls.control = cls.runs.pop("swaps_next")

    def compared(self) -> list[Result]:
        return [result for result in self.results if not result["incomplete"]]

    def test_every_function_is_measured(self) -> None:
        self.assertTrue(self.compared())
        self.assertEqual(sorted(result["function"] for result in self.results), sorted(self.runs))
        self.assertEqual({result["function"] for result in self.results if result["incomplete"]}, INCOMPLETE)

    def test_steps_do_not_grow_faster_than_predicted(self) -> None:
        for result in self.compared():
            with self.subTest(result["function"], prediction=result["big_o"]):
                grown = growth(result["terms"], self.runs[result["function"]])
                print(f"{result['function']}: {result['big_o']}, steps / prediction grows by {grown:.2f}")
                self.assertLess(grown, MAX_GROWTH)

    def test_lower_prediction_is_refused(self) -> None:
        """The right answers and the lower ones are written by hand, so this does not depend on the tool."""
        for function, runs in self.runs.items():
            right = [ROWS, TOTAL]
            too_low = ([ROWS], [TOTAL], [ROWS, ROW], [ROWS, ROW + ROW], [ROWS + ROWS, ROW])
            if function == "ex::sum_of":
                right, too_low = [ROW], ([[]],)  # a term without factors is constant
            with self.subTest(function):
                self.assertLess(growth(right, runs), MAX_GROWTH)
                for terms in too_low:
                    self.assertGreater(growth(terms, runs), MAX_GROWTH, terms)

    def test_row_that_moves_along_is_refused(self) -> None:
        """Rows + entries is too low for the control in count_steps.cpp, and rows * longest row is right."""
        self.assertGreater(growth([ROWS, TOTAL], self.control), MAX_GROWTH)
        self.assertLess(growth([ROWS + ROW], self.control), MAX_GROWTH)

    def test_nothing_measured_is_refused(self) -> None:
        terms = self.compared()[0]["terms"]
        runs = self.runs[self.compared()[0]["function"]]
        for name, broken in {
            "no runs": [],
            "one size": runs[:1],
            "no steps": [run | {"steps": 0} for run in runs],
            "nothing visited": [run | {"sum": 0} for run in runs],
        }.items():
            with self.subTest(name), self.assertRaises(ValueError):
                growth(terms, broken)


if __name__ == "__main__":
    unittest.main()
