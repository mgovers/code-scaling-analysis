---
# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0
name: analyze-project
description: Run csa-complexity on another C++ code base and read the results critically. Use when asked for the complexity of a function, file or project outside this repository.
---

# Analyze another code base

1. **Leave the code as it is.** Put a checkout in `tmp/` if you need one, and do not modify it. Its build needs to be
   configured only to get compiler flags; do not configure or build code that the user does not trust.
2. **Find the compiler flags.** With a `compile_commands.json` (CMake: `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`), pass its
   directory with `-p`. Otherwise give the flags after `--`: the language standard, include paths and macros. Use `-I`
   for libraries whose cost should count: functions from a directory given with `-isystem` are not analyzed. Unless they
   are known to be constant, they are left out and listed under `not counted`. CMake uses `-isystem` for the libraries
   that it finds, so check for it in a `compile_commands.json`.
3. **Check that the code parses.** Run without `--hide-diagnostics` first. Missing headers make function bodies
   disappear, and the results then look better than they are. Fix the flags until the errors that matter are gone.
4. **Start with one file,** then widen the scope. `--path-filter=<part of the path>` also reports functions from
   headers. Large files can take minutes and several gigabytes of memory: run one at a time, and use a release build of
   the tool.
5. **Read the result with suspicion:**
   - `at least` before the class (in JSON: `"incomplete": true`) means that something is missing, so the function itself
     can be in a higher class. What is missing is in the result, see *What is not known* in the
     [README](../../../README.md#what-is-not-known):
     - `iter@N` is a loop whose number of iterations is not known. Look at line N.
     - `unknown(f)` is the cost of one call of `f`, which is only declared here or compiled in another file. Look it up,
       and fill it in with `--bound 'unknown(f)=...'`.
     - `not counted` lists library functions that are left out, such as copying a vector.
   - A surprisingly low result for a function with loops deserves a look at the source, more than a high one.
   - `depth(f)` marks recursion. The result is then a lower bound: a naive Fibonacci function gets `linear`, but is
     exponential.
   - `total(i)` over a loop variable is a sum that can be quadratic, although the class says `linear`.
   - Loops that count down or divide are `iter@N` for now. Work out their size by hand.
6. **Use hints only for facts about the input,** such as how two sizes relate (`--bound`) or that rows are parts of one
   array (`--partitioned`). State every hint next to the result, as an assumption.

Report the command, the results in terms the user knows, which parts you checked against the source, and what is
missing. Turn wrong results into test cases with the `add-test-case` skill.
