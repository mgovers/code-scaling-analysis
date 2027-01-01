# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Give the release build of csa-complexity at a commit a key, so that a pull request can use the one that main stored.

Usage, in the repository: tool_key.py base --container id [--output file]

`base` is the commit to build, in a directory of its own; HEAD is what runs the build. On main, both are the same.
Two builds have the same key only if everything is the same that can change the tool. The line `key=...` is added to the
output, a file of GitHub Actions for a step. If something cannot be determined, this script fails, and there is no key.
"""

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
from pathlib import Path

from needs_comparison import NO_EFFECT

# The build of the base has its own sources, so those of HEAD do not matter. The rest of HEAD does: the workflow with
# the commands and the version of LLVM, and the locked versions of CMake and Ninja.
NOT_FROM_HEAD = re.compile(r"(src|tests)/.*")

DOCKER = "/var/run/docker.sock"  # GitHub mounts it in the container of a job


def run(*command: str) -> bytes:
    return subprocess.run(command, check=True, stdout=subprocess.PIPE).stdout


def files(commit: str, *ignored: re.Pattern[str]) -> list[str]:
    """Mode, type, hash and path of every file that can have an effect."""
    entries = [os.fsdecode(entry) for entry in run("git", "ls-tree", "-r", "-z", "--full-tree", commit).split(b"\0")]
    return [e for e in entries if e and not any(p.fullmatch(e.partition("\t")[2]) for p in (NO_EFFECT, *ignored))]


def image(container: str) -> str:
    """The hash of the image that the container was made from: its tag can point to another one tomorrow."""
    if not re.fullmatch(r"[0-9a-f]{12,64}", container):
        raise ValueError(f"not the id of a container: {container!r}")
    url = f"http://localhost/containers/{container}/json"
    found = json.loads(run("curl", "-sS", "--fail", "--max-time", "20", "--unix-socket", DOCKER, url))["Image"]
    if not re.fullmatch(r"sha256:[0-9a-f]{64}", found):
        raise ValueError(f"not the hash of an image: {found!r}")
    return found


def environment(container: str) -> dict[str, str | list[str]]:
    packages = run("dpkg-query", "--show", "--showformat", "${Package} ${Version} ${Architecture}\n").decode()
    return {
        "image": image(container),
        # all of them: LLVM, libstdc++, the linker, and what those need
        "packages": sorted(packages.splitlines()),
        "tools": [run(tool, "--version").decode() for tool in ("clang++", "cmake", "ninja")],
        # it is in the names of source files that the compiler puts in the tool
        "directory": str(Path.cwd()),
    }


def digest(value: object) -> str:
    return hashlib.sha256(json.dumps(value, sort_keys=True).encode()).hexdigest()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.partition("\n")[0])
    parser.add_argument("base", help="the commit to build")
    parser.add_argument("--container", required=True, help="the id of the container that this runs in")
    parser.add_argument("--output", type=Path, help="add `key=...` to this file")
    options = parser.parse_args()

    inputs = {
        "base": files(options.base),
        "head": files("HEAD", NOT_FROM_HEAD),
        **environment(options.container),
    }
    # to see which one differs between two runs
    for name, value in inputs.items():
        print(f"{name}: {digest(value)}")
    key = f"release-tool-{digest(inputs)}"
    print(key)
    if options.output:
        with options.output.open("a", encoding="utf-8") as file:
            file.write(f"key={key}\n")


if __name__ == "__main__":
    sys.exit(main())
