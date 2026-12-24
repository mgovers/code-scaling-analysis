---
# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0
name: compare-results
description: Compare the results of two versions of csa-complexity on the same code and explain every kind of difference. Use after any change to the analysis, before a pull request, or when a refactoring should not change results.
---

# Compare results between two versions

This is about two versions of the tool, which `src/compare/compare_tools.py` compares. For two versions of the analyzed
code there is `src/compare/compare.py`; do not use it here, because it does not report results that became lower.

For a pull request, the "Compare with main" check does steps 1 to 3 on the test cases and the standard library. Read its
report in the job summary, or in the log if the summary says that it does not have everything, and do the steps yourself for
a larger code base.

1. **Build both versions** in separate directories, for example the base in a git worktree below `tmp/`. Use the same
   compiler and the same build type, preferably the `release` preset.
2. **Choose the input:** all files in `tests/cases/`, `tests/compare/standard_headers.cpp`, and at least one larger code
   base. See the `analyze-project` skill for how to run the tool on one.
3. **Compare:** `uv run src/compare/compare_tools.py <base>/csa-complexity <new>/csa-complexity <files or directories>`.
   Compiler flags follow after `--`; the options of the tool go in `--option=`, such as `--option=--path-filter=/src/`.
   Give one tool twice if you are not sure that its output is stable. The report has every change, once for each file in
   which it occurs, with the most suspicious ones first. Also read what it says about inputs that were not compared, or
   have compile errors.
4. **For a refactoring,** nothing may have changed. Stop here if that is so.
5. **Group the changes by cause:** one change in the analysis often affects hundreds of entries. Name for each group the
   cause, the number of entries and one example.
6. **Look at lower results first.** For every distinct function whose class or degree dropped, read its source and work out
   the right answer. A lower result is an improvement only if you can say why the old one was too high. Do the same for
   results that disappeared or lost an unknown.
7. **Treat what you cannot explain as a bug.**

Report the groups with their counts, the functions that you checked against the source, and those that you did not check.
