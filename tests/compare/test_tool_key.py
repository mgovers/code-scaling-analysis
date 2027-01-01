# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Tests of src/compare/tool_key.py, in a made-up repository and with made-up programs that print a file."""

import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).parents[2] / "src" / "compare" / "tool_key.py"

SOURCE = "src/complexity/calls.cppm"
PROGRAMS = {
    "curl": json.dumps({"Image": f"sha256:{'a' * 64}"}),
    "dpkg-query": "clang-23 1:23.1.9 amd64\nlibstdc++-15-dev 15.2.0 amd64\n",
    "clang++": "clang version 23.1.9\n",
    "cmake": "cmake version 4.5.1\n",
    "ninja": "1.13.1\n",
}


class ToolKey(unittest.TestCase):
    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        top = Path(directory.name).resolve()
        self.root, self.programs, self.output = top / "repository", top / "bin", top / "output"
        self.programs.mkdir()
        for name, text in PROGRAMS.items():
            self.program(name, text)
        for name in (SOURCE, "CMakePresets.json", "uv.lock", "README.md", ".github/workflows/checks.yml"):
            self.write(name, "one\n")
        self.git("init", "-q")
        self.commit()

    def program(self, name: str, text: str, status: int = 0) -> None:
        (self.programs / f"{name}.text").write_text(text)
        path = self.programs / name
        path.write_text(f'#!/bin/sh\ncat "$0.text"\nexit {status}\n')
        path.chmod(0o755)

    def write(self, name: str, text: str = "two\n") -> None:
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def git(self, *arguments: str) -> None:
        identity = ["-c", "user.name=test", "-c", "user.email=test@example.com", "-c", "commit.gpgsign=false"]
        subprocess.run(["git", *identity, *arguments], cwd=self.root, check=True)

    def commit(self) -> None:
        self.git("add", "-A")
        self.git("commit", "-q", "--no-verify", "-m", "change")

    def key(self, base: str = "HEAD", container: str = "0123456789ab", root: Path | None = None) -> str | None:
        """What the script adds to the output, or None if it fails."""
        self.output.write_text("")
        environment = {**os.environ, "PATH": f"{self.programs}{os.pathsep}{os.environ['PATH']}"}
        command = [sys.executable, str(SCRIPT), base, "--container", container, "--output", str(self.output)]
        done = subprocess.run(command, check=False, cwd=root or self.root, env=environment, capture_output=True)
        text = self.output.read_text()
        if done.returncode:
            self.assertEqual(text, "")
            return None
        self.assertRegex(text, r"\Akey=release-tool-[0-9a-f]{64}\n\Z")
        return text

    def test_same_as_main(self) -> None:
        main = self.key()
        self.assertEqual(self.key(container="ba9876543210"), main)
        # a pull request that changes the sources, tests and documentation: it has the same base
        for name in (SOURCE, "tests/CMakeLists.txt", "README.md"):
            self.write(name)
        self.commit()
        self.assertEqual(self.key("HEAD^1"), main)

    def test_files_of_the_base(self) -> None:
        keys = [self.key()]
        for name in (SOURCE, "tests/CMakeLists.txt", "CMakeLists.txt", "CMakePresets.json", "something/new"):
            self.write(name)
            self.commit()
            keys.append(self.key())
        (self.root / SOURCE).chmod(0o755)
        self.commit()
        keys.append(self.key())
        self.git("mv", SOURCE, "src/complexity/other.cppm")
        self.commit()
        keys.append(self.key())
        self.assertNotIn(None, keys)
        self.assertEqual(len(set(keys)), len(keys))

    def test_no_effect_in_the_base(self) -> None:
        before = self.key()
        self.write("README.md")
        self.write("tests/cases/new/new.cpp")
        self.commit()
        self.assertEqual(self.key(), before)
        self.git("rm", "-qr", "tests/cases")
        self.commit()
        self.assertEqual(self.key(), before)

    def test_what_the_change_builds_with(self) -> None:
        main = self.key()
        for name in (".github/workflows/checks.yml", ".github/actions/x/action.yml", "uv.lock", "uv.toml"):
            with self.subTest(name):
                self.write(name)
                self.commit()
                self.assertNotIn(self.key("HEAD^1"), (main, None))
                self.git("reset", "-q", "--hard", "HEAD^1")

    def test_environment(self) -> None:
        keys = [self.key()]
        for name, text in PROGRAMS.items():
            self.program(name, text.replace("a" * 64, "b" * 64) if name == "curl" else f"{text}other\n")
            keys.append(self.key())
        copy = self.root.with_name("elsewhere")
        self.git("clone", "-q", ".", str(copy))
        keys.append(self.key(root=copy))
        self.assertNotIn(None, keys)
        self.assertEqual(len(set(keys)), len(keys))

    def test_no_key(self) -> None:
        self.assertIsNone(self.key("no-such-commit"))
        for container in "", "../images/x":
            self.assertIsNone(self.key(container=container))
        for text in "", "{}", '{"Image": "ubuntu:26.04"}':
            self.program("curl", text)
            self.assertIsNone(self.key())
        for name, text in PROGRAMS.items():
            with self.subTest(name):
                self.program("curl", PROGRAMS["curl"])
                self.program(name, text, status=1)
                self.assertIsNone(self.key())
                self.program(name, text)


if __name__ == "__main__":
    unittest.main()
