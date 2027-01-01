# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Run clang-tidy on the sources of this project: on all of them, or only on those that changed against a base.

Usage, in the repository, after a build: check_tidy.py [--base commit] [-j jobs] [-p build directory] [--list]

With --base, the files that differ between the merge base with that commit and the working tree are checked, and those
that import a module of one of them, directly or through other modules. All are checked if a file differs that is not
known to leave the findings in other files as they are, or if the difference cannot be determined. Untracked files are
not seen.

Exit status: that of run-clang-tidy; 0 if there is nothing to check; 2 if the compilation database has none of the
sources.
"""

import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

CHECKED = re.compile(r"src/complexity/.*\.(cpp|cppm)|tests/[^/]*\.cpp")

# Too much is found rather than too little, such as an import in a comment: that only checks more files.
EXPORTS = re.compile(r"^\s*export\s+module\s+([\w.:]+)", re.MULTILINE)
# a unit that implements a module imports it
IMPORTS = re.compile(r"(?:\bimport|^\s*module)\s+([\w.:]+)", re.MULTILINE)

# What cannot change what clang-tidy finds in a checked file. A change of anything else that is not checked itself,
# such as the configuration, the version of LLVM, the compiler flags or this script, is a reason to check all files.
NO_EFFECT = re.compile(
    r""".*\.md
    | LICENSE | LICENSES/.* | REUSE\.toml
    | \.gitignore | \.gersemirc | \.clang-format | \.pre-commit-config\.yaml
    | \.agents/.* | \.claude/.* | \.vscode/.*
    | \.github/(ISSUE_TEMPLATE/.* | dependabot\.yml | workflows/(checks|weekly)\.yml)
    | \.github/actions/base-tool/.*    # like these workflows, not a part of "Build and test", which is in build.yml
    | src/compare/.*
    | tests/(cases|cli|compare)/(?!(.*/)?CMakeLists\.txt$).*   # code to analyze and tests that no checked file includes
    """,
    re.VERBOSE,
)


def git(*arguments: str) -> bytes:
    return subprocess.run(["git", *arguments], check=True, capture_output=True).stdout


def changed_files(base: str) -> list[str]:
    """The paths that differ from the merge base, with both names of a renamed file."""
    output = git("diff", "--name-only", "--no-renames", "--no-relative", "-z", "--merge-base", "--end-of-options", base)
    return [os.fsdecode(name) for name in output.split(b"\0") if name]


def sources(root: Path, build: Path) -> dict[str, str]:
    """The checked files in the compilation database: path in the repository to path in the database."""
    found = {}
    for entry in json.loads((build / "compile_commands.json").read_text()):
        # as run-clang-tidy writes it, to which its patterns are applied; pathlib does not collapse ".."
        path = os.path.normpath(Path(entry["directory"], entry["file"]))
        real = Path(path).resolve()
        if (
            real.is_file()
            and real.is_relative_to(root)
            and CHECKED.fullmatch(name := real.relative_to(root).as_posix())
        ):
            found[name] = path
    return found


def with_importers(root: Path, changed: list[str], names: list[str]) -> set[str] | None:
    """`changed` and the files of `names` that import one of them, also indirectly. None if that cannot be told."""
    texts = {name: (root / name).read_text(errors="replace") for name in names}
    imports = {name: set(IMPORTS.findall(text)) for name, text in texts.items()}
    # the names of partitions are relative to their module, which is not followed here
    if any(":" in module for modules in imports.values() for module in modules):
        return None
    selected = set(changed)
    new = selected
    while new:
        exported = {module for name in new for module in EXPORTS.findall(texts[name])}
        new = {name for name in names if imports[name] & exported} - selected
        selected |= new
    return selected


def select(root: Path, base: str | None, names: list[str]) -> tuple[list[str], str]:
    """Which of `names` to check, and why."""
    if not base:
        return names, "all files: no base given"
    try:
        changed = changed_files(base)
    except subprocess.CalledProcessError as error:
        return names, f"all files: no difference with {base!r}: {error.stderr.decode(errors='replace').strip()!r}"
    for name in changed:
        if not CHECKED.fullmatch(name) and not NO_EFFECT.fullmatch(name):
            return names, f"all files: {name!r} changed"
    selected = with_importers(root, [name for name in names if name in changed], names)
    if selected is None:
        return names, "all files: a module has partitions"
    return [name for name in names if name in selected], f"what changed against {base!r} and what imports it"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.partition("\n")[0])
    parser.add_argument("--base", help="check what changed against this commit; all files if empty or not given")
    parser.add_argument("-j", "--jobs", type=int, default=1, help="files at a time (default: 1)")
    parser.add_argument("-p", "--build", type=Path, help="directory with compile_commands.json (default: tmp/build)")
    parser.add_argument("--list", action="store_true", help="only show which files would be checked")
    options = parser.parse_args()

    root = Path(os.fsdecode(git("rev-parse", "--show-toplevel").removesuffix(b"\n"))).resolve()
    build = (options.build or root / "tmp" / "build").resolve()
    database = sources(root, build)
    if not database:
        print(f"error: no sources of this project in {str(build)!r}", file=sys.stderr)
        return 2

    names, reason = select(root, options.base, sorted(database))
    print(f"clang-tidy on {len(names)} of {len(database)} files, {reason}", flush=True)
    for name in names:
        print(f"  {name!r}", flush=True)
    # without a pattern, run-clang-tidy checks every file
    if options.list or not names:
        return 0
    patterns = [f"^{re.escape(database[name])}$" for name in names]
    command = ["run-clang-tidy", "-p", str(build), "-quiet", "-j", str(options.jobs), *patterns]
    return subprocess.run(command, check=False, cwd=root).returncode


if __name__ == "__main__":
    sys.exit(main())
