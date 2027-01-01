# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Decide whether a check has to run for what differs between a commit and HEAD.

Usage, in the repository: needs_comparison.py base [--check comparison|build] [--summary file] [--output file]

The checks are "Compare with main" and "Build and test". One does not have to run if every file that differs is on its
list of files without an effect. Only then, the line `skip=true` is added to the output, and the reason to the summary:
the files of GitHub Actions for a step. Anything else means that all has to run, also if this script fails.
"""

import argparse
import os
import re
import subprocess
import sys
from pathlib import Path
from typing import NamedTuple

# What neither check uses. Each entry here and below needs a proof: look for what reads the file, in the CMake files,
# the tests, src/compare, src/tidy, the workflow with its actions, and uv. A pattern for a whole directory also covers
# files that do not exist yet. If something that a check runs starts to include, read or link to a listed file, or
# starts to fail without one, take that file off the list.
NEITHER = r"""
    [^/]*\.md | docs/.*\.md | LICENSE | LICENSES/.*    # uv only has the name of README.md, and does not open it
    | \.agents/.* | \.claude/.* | \.vscode/.*
    | REUSE\.toml | \.clang-format | \.gersemirc | \.pre-commit-config\.yaml    # for "Formatting and licenses"
    | \.github/(ISSUE_TEMPLATE/.* | dependabot\.yml | workflows/weekly\.yml)
"""

# What cannot change the tool of the "Compare with main" check, neither how it is built nor what it gives for the same
# input. No run on main finds a mistake in this list. The key of a stored tool, in tool_key.py, leaves out these files
# as well.
NO_EFFECT = re.compile(
    NEITHER
    + r"""
    # for "Build and test", which also runs the only test that reads src/tidy. That test does not use the build, so the
    # release build adds nothing to it
    | \.clang-tidy | src/tidy/.*
    # The tests. Not a CMakeLists.txt, which is part of the CMake project of the tool, and not standard_headers.cpp,
    # which the workflow names: without it, the comparison fails. "Build and test" builds and runs the tests, but not
    # with the release preset, whose warnings are errors too: what fails only there is found by the next pull request
    # that runs this check
    | tests/(?!(.*/)?CMakeLists\.txt$ | compare/standard_headers\.cpp$).*
    """,
    re.VERBOSE,
)

# What cannot change the "Build and test" check: the build, the tests, and what clang-tidy finds. So not src/compare,
# src/tidy or anything in tests/. The tests do not read the workflows: they make up their own.
NO_EFFECT_ON_BUILD = re.compile(
    NEITHER
    + r"""
    | \.github/(workflows/checks\.yml | actions/base-tool/.*)    # for the other checks; this one is in build.yml
    """,
    re.VERBOSE,
)


class Check(NamedTuple):
    no_effect: re.Pattern[str]
    title: str
    skipped: str


CHECKS = {
    "comparison": Check(
        NO_EFFECT,
        "Comparison with main skipped",
        "Nothing was built, compared or tested here. All files that this pull request changes ({count}) are on the "
        "list of files that cannot change the tool, in `src/compare/needs_comparison.py`. Tests are on it and were "
        "not built or run with the release preset here.",
    ),
    "build": Check(
        NO_EFFECT_ON_BUILD,
        "Build and tests skipped",
        "Nothing was built, tested or checked with clang-tidy here. All files that this pull request changes ({count}) "
        "are on the list of files that cannot change the result, in `src/compare/needs_comparison.py`.",
    ),
}


def changed_files(base: str) -> list[str]:
    """The paths that differ between the two commits, with both names of a renamed file."""
    command = ["git", "diff-tree", "-r", "-z", "--name-only", "--no-renames", "--ignore-submodules=none"]
    output = subprocess.run([*command, "--end-of-options", base, "HEAD"], check=True, stdout=subprocess.PIPE).stdout
    return [os.fsdecode(name) for name in output.split(b"\0") if name]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.partition("\n")[0])
    parser.add_argument("base", help="the commit to compare HEAD with")
    parser.add_argument("--check", choices=CHECKS, default="comparison", help="which check (default: comparison)")
    parser.add_argument("--summary", type=Path, help="add the reason to this file, as Markdown, if nothing has to run")
    parser.add_argument("--output", type=Path, help="add `skip=true` to this file if nothing has to run")
    options = parser.parse_args()
    check = CHECKS[options.check]

    changed = changed_files(options.base)
    if not changed:
        print("Everything runs: no file differs from the base, which is not expected.")
        return
    if unknown := [name for name in changed if not check.no_effect.fullmatch(name)]:
        # GitHub runs `##[command]` anywhere in a line of the log, and the name is not to be trusted
        example = repr(unknown[0]).replace("#", r"\x23")
        print(f"Everything runs: {len(unknown)} of {len(changed)} changed files can have an effect, such as {example}")
        return

    reason = check.skipped.format(count=len(changed))
    print(reason)
    if options.summary:
        with options.summary.open("a", encoding="utf-8") as file:
            file.write(f"## {check.title}\n\n{reason}\n")
    # last, so that an error above means that everything runs
    if options.output:
        with options.output.open("a", encoding="utf-8") as file:
            file.write("skip=true\n")


if __name__ == "__main__":
    sys.exit(main())
