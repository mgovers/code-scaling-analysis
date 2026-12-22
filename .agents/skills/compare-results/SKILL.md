---
# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0
name: compare-results
description: Compare the results of two versions of csa-complexity on the same code and explain every kind of difference. Use after any change to the analysis, before a pull request, or when a refactoring should not change results.
---

# Compare results between two versions

This is about two versions of the tool. For two versions of the analyzed code there is `src/compare/compare.py`; do not use
it here, because it does not report results that became lower.

1. **Build both versions** in separate directories, for example the base in a git worktree below `tmp/`. Use the same
   compiler and the same build type.
2. **Choose the input:** all files in `tests/cases/`, and at least one larger code base. See the `analyze-project` skill for
   how to run the tool on one.
3. **Run both on the same input files, by the same path,** because the output contains absolute paths, and with the same
   options: `<build>/src/complexity/csa-complexity --json --hide-diagnostics <files> -- -std=c++23 > new.json`. Compare
   the compiler flags literally: `-I` and `-isystem` give different results. Run them one after the other if memory is
   short. Run one version twice if you are not sure that its output is stable.
4. **For a refactoring,** the files must be identical. Stop here if they are.
5. **Otherwise, match the entries** by function, file and line. List what appeared, what disappeared, and what changed in
   `cost`, `big_o`, `class` or `recursive`.
6. **Group the changes by cause,** not by function: one change in the analysis often affects hundreds of entries. Name for
   each group the cause, the number of entries and one example.
7. **Look at lower results first.** For every distinct function whose class or degree dropped, read its source and work out
   the right answer. A lower result is an improvement only if you can say why the old one was too high.
8. **Treat what you cannot explain as a bug.**

Report the groups with their counts, the functions that you checked against the source, and those that you did not check.
