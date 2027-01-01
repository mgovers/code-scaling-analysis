# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Tests of src/tidy/check_tidy.py, in a made-up repository.

Its run-clang-tidy only writes down its arguments.
"""

import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).parents[2] / "src" / "tidy" / "check_tidy.py"

# two files of which one name ends like the other, so that a pattern that is not anchored selects both
TEXTS = {
    "src/complexity/calls.cppm": "export module calls;\n",
    "src/complexity/xcalls.cppm": "export module other;\n",
    "src/complexity/calls.cpp": "module calls;\n",
    "src/complexity/loops.cppm": "export module loops;\nexport import calls;\n",
    "tests/test_a+b.cpp": "import loops;\n",
}
SOURCES = tuple(TEXTS)
ALL = list(SOURCES)
CALLS, XCALLS, IMPLEMENTATION, LOOPS, TEST = SOURCES

FAKE = """#!{python}
import json, pathlib, sys
pathlib.Path(__file__).with_suffix(".calls").write_text(json.dumps(sys.argv[1:]))
sys.exit(3)
"""


class CheckTidy(unittest.TestCase):
    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        top = Path(directory.name).resolve()
        self.root = top / "repository"
        self.fake = top / "bin" / "run-clang-tidy"
        self.fake.parent.mkdir()
        self.fake.write_text(FAKE.format(python=sys.executable))
        self.fake.chmod(0o755)
        for name in (*SOURCES, "README.md", ".clang-tidy", ".github/actions/install-llvm/action.yml"):
            self.write(name, TEXTS.get(name, "one\n"))
        build = self.root / "tmp" / "build"
        build.mkdir(parents=True)
        entries = [{"directory": str(build), "file": str(self.root / name)} for name in SOURCES]
        (build / "compile_commands.json").write_text(json.dumps(entries))
        self.write(".gitignore", "tmp/\n")
        self.git("init", "-q")
        self.commit()

    def write(self, name: str, text: str = "one\n") -> None:
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def change(self, name: str) -> None:
        self.write(name, TEXTS.get(name, "") + "// two\n")

    def git(self, *arguments: str) -> None:
        identity = ["-c", "user.name=test", "-c", "user.email=test@example.com", "-c", "commit.gpgsign=false"]
        subprocess.run(["git", *identity, *arguments], cwd=self.root, check=True)

    def commit(self) -> None:
        self.git("add", "-A")
        self.git("commit", "-q", "--no-verify", "-m", "change")

    def check(self, base: str = "HEAD^1", directory: str = ".") -> list[str]:
        """The files that run-clang-tidy is asked to check, as it selects them with its patterns."""
        calls = self.fake.with_suffix(".calls")
        calls.unlink(missing_ok=True)
        environment = {**os.environ, "PATH": f"{self.fake.parent}{os.pathsep}{os.environ['PATH']}"}
        command = [sys.executable, str(SCRIPT), "--base", base]
        status = subprocess.run(
            command, check=False, cwd=self.root / directory, env=environment, stdout=subprocess.DEVNULL
        ).returncode
        if not calls.exists():
            self.assertEqual(status, 0)
            return []
        self.assertEqual(status, 3)
        arguments = json.loads(calls.read_text())
        patterns = re.compile("|".join(arguments[arguments.index("-j") + 2 :]))
        return [name for name in SOURCES if patterns.search(str(self.root / name))]

    def test_changed_sources(self) -> None:
        expected = {
            CALLS: [CALLS, IMPLEMENTATION, LOOPS, TEST],
            XCALLS: [XCALLS],
            IMPLEMENTATION: [IMPLEMENTATION],
            LOOPS: [LOOPS, TEST],
            TEST: [TEST],
        }
        for name, checked in expected.items():
            with self.subTest(name):
                self.change(name)
                self.commit()
                self.assertEqual(self.check(), checked)

    def test_nothing_to_check(self) -> None:
        self.write("README.md", "two\n")
        self.write("tests/cases/x/x.cpp")
        self.write(".github/workflows/checks.yml")
        self.write(".github/actions/base-tool/action.yml")
        self.commit()
        self.assertEqual(self.check(), [])

    def test_what_can_change_other_files(self) -> None:
        for name in (
            ".clang-tidy",
            ".github/actions/install-llvm/action.yml",
            ".github/workflows/build.yml",
            "something/new",
            "tests/cases/CMakeLists.txt",
        ):
            with self.subTest(name):
                self.change(name)
                self.commit()
                self.assertEqual(self.check(), ALL)

    def test_deleted(self) -> None:
        self.git("rm", "-q", XCALLS)
        self.commit()
        self.assertEqual(self.check(), [])
        self.git("rm", "-q", ".clang-tidy")
        self.commit()
        self.assertEqual(self.check(), [name for name in ALL if name != XCALLS])

    def test_renamed(self) -> None:
        self.git("mv", ".clang-tidy", "notes.md")
        self.commit()
        self.assertEqual(self.check(), ALL)

    def test_uncommitted(self) -> None:
        self.change(XCALLS)
        self.assertEqual(self.check("HEAD", directory="src"), [XCALLS])

    def test_partitions(self) -> None:
        self.write(LOOPS, TEXTS[LOOPS] + "import :part;\n")
        self.assertEqual(self.check("HEAD"), ALL)

    def test_no_base(self) -> None:
        for base in ("", "no-such-commit", "HEAD^1"):
            with self.subTest(base):
                self.assertEqual(self.check(base), ALL)


if __name__ == "__main__":
    unittest.main()
