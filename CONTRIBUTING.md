<!--
SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>

SPDX-License-Identifier: MPL-2.0
-->

# Contributing

Thank you for helping to improve `csa-complexity`. The [README](README.md) explains what the tool does and how to read its
results. This file explains how to change it.

## Set up, build and test

You need:

- [uv](https://docs.astral.sh/uv/), which provides CMake, Ninja, the formatters and pre-commit;
- LLVM and Clang 23 with development files, with `clang++` and `clang-scan-deps` on your `PATH`. On Debian and Ubuntu, these
  are the packages `clang-23 clang-tidy-23 clang-tools-23 llvm-23-dev libclang-23-dev libclang-cpp23-dev`, in
  `/usr/lib/llvm-23/bin`;
- a recent C++ standard library. The tool is developed with libstdc++ 15; older ones are not tested;
- for the tests, [doctest](https://github.com/doctest/doctest). CMake uses an installed one from version 2.5 on, and
  otherwise downloads it and checks its hash. `-DFETCHCONTENT_TRY_FIND_PACKAGE_MODE=NEVER` always downloads it.

```bash
uv sync
uv run pre-commit install
uv run cmake --preset default
uv run cmake --build --preset default
uv run ctest --preset default
```

The presets build with `clang++`, also when the default compiler of your system is another one. If CMake finds the wrong
LLVM, add `-DLLVM_DIR=$(llvm-config --cmakedir) -DClang_DIR=$(llvm-config --libdir)/cmake/clang`. The `release` preset
builds a faster tool, for large inputs. Linking and analyzing take a lot of memory: limit the build with `--parallel 2` if
yours is short.

The `sanitize` preset builds with AddressSanitizer and UndefinedBehaviorSanitizer, and needs their runtime libraries
(`libclang-rt-23-dev`). A [weekly run](.github/workflows/weekly.yml), which can also be started by hand, tests with it.
The preset turns off manual poisoning (`allow_user_poisoning=0`): LLVM's allocator poisons memory in the instrumented
code of this project, and the LLVM libraries, which are built without it, do not unpoison it.

With the presets, a warning in the code of this project is an error. If another version of the compiler warns about more, add
`-DCMAKE_COMPILE_WARNING_AS_ERROR=OFF` each time that you run `cmake --preset`.

Put temporary files in `tmp/`, which git ignores.

## What a correct result is

- **Too low is the worst error.** Except for recursive functions, a result is meant as an upper bound on how the cost
  grows. A result that is too high is imprecise; one that is too low is misleading.
- **Do not guess.** If the analysis cannot derive something, the result has to show that. It must not silently count as
  constant: show it as `unknown(...)`, or mark the result as incomplete.
- **Only list what is constant.** `csa.library` has the functions that are known to be constant, with a rule per group. Do
  not add a function because it usually is, and never turn the list around: what is forgotten has to show up as unknown.
  The same goes for the lookups in maps and sets that it recognizes.
- **Derive first, hint second.** Prefer an analysis that derives a cost from the code. Hints such as `--bound` are for facts
  that are not in the code, for example what is known about the input.
- **No special cases for one project.** Code in `src/` must not depend on the names or habits of a particular code base that
  the tool is used on. Knowledge about the standard library is fine.

## Tests

Every change in behavior needs a test. Changes to the analysis get a case in `tests/cases/<name>/<name>.cpp`; the
start of `tests/test_cases.cpp` describes the format. The command line is tested in `tests/cli/`, the flag filter in
`tests/test_flags.cpp`, the arithmetic in `tests/test_polynomial.cpp`, and the choice of files for clang-tidy in
`tests/tidy/`. The comparison of two results is tested in
`tests/compare/`, with one made-up example per rule. `tests/cli/check_headers.cmake` runs the tool on the
standard library, and only checks that it does not crash and gives results.

Each case is a test of its own in ctest, such as `uv run ctest --preset default -R '^case_loops$'`. The presets run four at
a time, or two with sanitizers; `-j` changes that. Each process takes up to 0.3 GB. After you add or rename a case, build
first: that runs CMake, which makes the list.

Each test has a time limit, and so has each time that one runs the tool: 300 and 60 seconds, many times what they need.

- **Work out the expected answer by hand,** from the code in the case, and explain it in a comment if it is not obvious.
  Never copy what the tool prints: that only tests that the tool does what it does.
- **Write down known gaps** as `// XFAIL:` with the correct answer. A test fails as soon as the tool gives that answer, and
  the line then becomes a `// CHECK:`.
- **Mark what is right by accident** as `// ACCIDENTAL:` instead of `// CHECK:`, if the answer is only right because two
  errors of the analysis cancel out. Say which two in a comment above the line, with an empty comment line between. It
  passes and fails like a `// CHECK:`. If it fails because one of the two was repaired, and the new result is too high or
  marked as incomplete, the line becomes an `// XFAIL:` with the same right answer. If the new result is too low without a
  sign, the change is wrong. If both are repaired, the line becomes a `// CHECK:`; no test asks for that.
- **Add a control:** a similar function for which the result must not change. For a function that became cheaper, add one
  that looks alike but is not cheap.
- **Keep cases small and self-contained.** Reduce them from real code; do not copy code with another license.
- Keep each expectation on a line of its own, with an empty comment line or code around the list. The formatter can merge
  it into running text otherwise, and then the test fails.

The tests in `tests/counted/` run the functions of a test case at growing sizes, count the steps, and fail if those grow
faster than the prediction. They are not a part of the normal tests. So far they cover one case, `loop_spellings`:

```bash
uv run cmake --build --preset default --target counted_tests
```

They can show that a prediction is too low, but never that it is right: only an input that reaches the bad case shows an
error, and the inputs are chosen by hand. They do not see a prediction that is too high, compare nothing if a result is
incomplete, and do not count what compiled code of a library does, such as `memmove`. Only add code of this project: it is
built and run.

## When results change

Compare the results before and after your change, on the test cases and on at least one larger code base. Explain in the
pull request every *kind* of difference. Look first at results that became lower, and check those against the source. A
difference that you cannot explain is a bug.

For every pull request, the "Compare with main" check does this for the test cases and the standard library, with the tool
of the base and that of the merge. The report is in the summary of the check, and all of it is in the log. A result that
changed does not make the check fail: you and the reviewer decide whether it is right. The check fails if nothing could be
compared, if the release build or its tests fail, or if only the new tool crashes, fails or exceeds the time limit on an
input. It skips all of this, and says so in the summary, if every changed file is on
[a list](src/compare/needs_comparison.py) of what cannot change the tool, such as documentation and most of `tests/`. Such
a pull request does not build or run its tests with the `release` preset. "Build and test" skips everything in the same
way, but has a list of its own in that file, without the tests. To compare on other code, or before you push, build both
versions and run:

```bash
uv run src/compare/compare_tools.py <tool of main> <new tool> <files or directories> -- -std=c++23
```

`--help` lists the options, such as `-p` for a directory with `compile_commands.json`.

## Structure of the code

The modules in `src/complexity/` depend on each other in one direction only. Each one imports only modules above it:

| module | responsible for |
|---|---|
| `csa.polynomial` | symbolic costs; does not know about Clang |
| `csa.symbols` | names of sizes |
| `csa.summary` | what is known about a function, without reference to the AST |
| `csa.changes` | whether a variable can change before it is used |
| `csa.ranges` | what an expression ranges over |
| `csa.counters` | what a loop counts up to, if that is proven |
| `csa.index_ranges` | from where to where a range goes that is made from its two ends |
| `csa.partitions` | whether each iteration has a part of its own, if that is proven |
| `csa.loops` | how often loops run, and partitions |
| `csa.library` | which functions without analyzed code are constant, and what a lookup in a map or set runs |
| `csa.calls` | which function is called, and what a call costs |
| `csa.cost` | the recursion over statements and functions |
| `csa.flags` | which compiler flags are passed on; stands on its own |
| `csa.analysis` | running Clang and collecting the results |

`src/compare/compare.py` compares the results of one tool for two versions of a code base, and
`src/compare/compare_tools.py` those of two versions of the tool for the same code. They only know the JSON output, not the
modules above. `src/compare/needs_comparison.py` decides whether a pull request needs the second, and
whether it needs "Build and test", and `src/compare/tool_key.py` whether it can use the tool that main built and stored.

Keep the exported interfaces small, and put a decision in one place: if two modules need the same answer, they should ask
the same function.

## Code style

The formatters in pre-commit decide on the layout. For Python, [ruff](pyproject.toml) also looks for mistakes and outdated
code and asks for type annotations, which [ty](pyproject.toml) checks. For C++, prefer in addition the patterns of C++23
over older ones:

- **Ranges and views** instead of loops with an index or iterators, where that is easier to read.
- **Concepts** instead of `std::enable_if` or templates without constraints.
- **`std::optional` and `std::expected`** for results that can be missing or fail, with their monadic operations (`and_then`,
  `transform`, `or_else`) instead of a chain of checks.
- **`std::print`, `std::println` and `std::format`** instead of streams (`<<`), `printf` or joining strings with
  `std::to_string`.
- **Curly braces to initialize,** also for members and temporaries: `Factory factory{options}`, `: opts_{opts}`. They reject
  conversions that lose information. Use parentheses where braces would mean a list of elements, as in
  `std::vector<int> zeros(n)` and `std::string line(80, '-')`. Existing code has both: check the meaning if you convert it.

Use LLVM's streams only where LLVM or Clang needs one, such as for printing a type, or for `write_escaped`: text from the
analyzed code or its compiler flags must not reach the terminal unescaped. The tool prints its results with
`std::print`, and its messages with `llvm::errs()`. Do not mix the two for the same output: each has its own buffer, so
the order can change.

[clang-tidy](.clang-tidy) 23 looks for mistakes and for part of this style. Every warning is an error, and the "Build and
test" check runs it. To run it yourself on what you changed against `main`, and on what imports that, build first, after every
change to a module, and then (untracked files are not seen):

```bash
uv run src/tidy/check_tidy.py --base main
```

Without `--base`, it checks all files, which takes about 7 minutes and up to 4.5 GB of memory for the largest ones: raise
`-j` only if you have that much for each.

A pull request checks the sources that it changes and those that import them, also through other modules. It checks all
sources if it changes something that could change the findings elsewhere, such as `.clang-tidy`, the version of LLVM or
the compiler flags: [the script](src/tidy/check_tidy.py) lists what is known not to. So it does not find what a new patch
version of LLVM finds in the other files. The check of `main` after the merge looks at all files.

It checks only a part of the style above: streams, joining strings with `std::to_string`, templates without constraints,
monadic operations and curly braces are for you and the reviewer.

## Commits and pull requests

- One topic per commit, with a message that says what changes and why. Separate restructuring from changes in behavior.
- The tests and `uv run pre-commit run --all-files` pass. Add new files with `git add` first:
  the hooks skip files that git does not track. If they reformat a file, add it again and commit once more. They also
  refuse hidden characters, such as a no-break space: write an escape in code that needs one.
- Every file has a copyright and license header ([REUSE](https://reuse.software/)). Contributions are licensed under the
  [MPL-2.0](LICENSE).
- You may use AI tools, but none is needed. You are responsible for what you submit: understand it, and check the claims
  in it. [AGENTS.md](AGENTS.md) has instructions for coding agents, and `.agents/skills/` has step-by-step guides for
  recurring tasks that are useful without an agent too.

Report security problems as described in [SECURITY.md](SECURITY.md), not in a public issue.
