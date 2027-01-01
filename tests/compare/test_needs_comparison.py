# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Tests of src/compare/needs_comparison.py, in a made-up repository."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).parents[2] / "src" / "compare" / "needs_comparison.py"

SOURCE = "src/complexity/calls.cppm"
NO_EFFECT = (
    "README.md",
    "docs/design/costs.md",
    ".agents/skills/spar/SKILL.md",
    ".clang-tidy",
    "src/tidy/check_tidy.py",
    ".github/workflows/weekly.yml",
    # no part of the tool
    "tests/cases/loops/loops.cpp",
    "tests/cases/new/notes.md",
    "tests/test_cases.cpp",
    "tests/cli/helpers.cmake",
)
# next to what has no effect, or with a name that looks like it
EFFECT = (
    SOURCE,
    "tests/CMakeLists.txt",
    "tests/cases/CMakeLists.txt",
    "tests/compare/standard_headers.cpp",
    "src/tests/test_cases.cpp",
    "docs/CMakeLists.txt",
    "README.md\n.cpp",
    ".github/workflows/checks.yml",
    ".github/workflows/build.yml",
    ".github/actions/install-llvm/action.yml",
    "src/compare/needs_comparison.py",
    "src/compare/compare_tools.py",
    "pyproject.toml",
    "uv.lock",
    "something/new",
)

# whether "Build and test" skips
BUILD = {
    "README.md": True,
    "docs/design/costs.md": True,
    ".github/workflows/weekly.yml": True,
    # unlike the comparison
    ".github/workflows/checks.yml": True,
    "tests/cases/loops/loops.cpp": False,
    "tests/cases/new/notes.md": False,
    "tests/test_cases.cpp": False,
    ".clang-tidy": False,
    "src/tidy/check_tidy.py": False,
    # next to what has no effect, and sources
    ".github/workflows/build.yml": False,
    ".github/actions/install-llvm/action.yml": False,
    "src/compare/needs_comparison.py": False,
    SOURCE: False,
    "uv.lock": False,
}


class NeedsComparison(unittest.TestCase):
    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        top = Path(directory.name).resolve()
        self.root = top / "repository"
        self.output, self.summary = top / "output", top / "summary"
        for name in ("README.md", SOURCE):
            self.write(name, f"one {name}\n")
        self.git("init", "-q")
        self.commit()

    def write(self, name: str, text: str = "two\n") -> None:
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def git(self, *arguments: str) -> None:
        identity = ["-c", "user.name=test", "-c", "user.email=test@example.com", "-c", "commit.gpgsign=false"]
        subprocess.run(["git", *identity, *arguments], cwd=self.root, check=True)

    def commit(self, *options: str) -> None:
        self.git("add", "-A")
        self.git("commit", "-q", "--no-verify", "-m", "change", *options)

    def skips(self, base: str = "HEAD^1", status: int = 0, check: str | None = None) -> bool:
        """Whether the script says so, in both files or in none."""
        for file in self.output, self.summary:
            file.write_text("before\n")
        command = [sys.executable, str(SCRIPT), base, "--output", str(self.output), "--summary", str(self.summary)]
        if check:
            command += ["--check", check]
        done = subprocess.run(command, check=False, cwd=self.root, capture_output=True)
        self.assertEqual(done.returncode, status, done.stderr)
        skipped = self.output.read_text() == "before\nskip=true\n"
        if not skipped:
            self.assertEqual(self.output.read_text(), "before\n")
        self.assertEqual("skipped" in self.summary.read_text(), skipped)
        return skipped

    def test_no_effect(self) -> None:
        for name in NO_EFFECT:
            with self.subTest(name):
                self.write(name)
                self.commit()
                self.assertTrue(self.skips())

    def test_effect(self) -> None:
        for name in EFFECT:
            with self.subTest(name):
                self.write(name)
                self.commit()
                self.assertFalse(self.skips())

    def test_build(self) -> None:
        for name, skipped in BUILD.items():
            with self.subTest(name):
                self.write(name)
                self.commit()
                self.assertEqual(self.skips(check="build"), skipped)

    def test_unknown_check(self) -> None:
        self.write("README.md")
        self.commit()
        self.assertFalse(self.skips(check="other", status=2))

    def test_mixed(self) -> None:
        for name in ("README.md", SOURCE, "SECURITY.md"):
            self.write(name)
        self.commit()
        self.assertFalse(self.skips())

    def test_renamed(self) -> None:
        for old, new, skipped in (
            ("README.md", "NOTES.md", True),
            ("NOTES.md", "src/NOTES.md", False),
            (SOURCE, "calls.md", False),
        ):
            with self.subTest(new):
                (self.root / new).parent.mkdir(parents=True, exist_ok=True)
                self.git("mv", old, new)
                self.commit()
                self.assertEqual(self.skips(), skipped)

    def test_deleted(self) -> None:
        for name, skipped in ("README.md", True), (SOURCE, False):
            with self.subTest(name):
                self.git("rm", "-q", name)
                self.commit("--allow-empty")
                self.assertEqual(self.skips(), skipped)

    def test_command_in_name(self) -> None:
        self.write("##[set-output name=skip;]true\n::error::x")
        self.commit()
        command = [sys.executable, str(SCRIPT), "HEAD^1"]
        log = subprocess.run(command, check=True, cwd=self.root, capture_output=True, text=True).stdout
        self.assertIn("set-output", log)
        self.assertNotIn("##[", log)
        self.assertEqual(log.count("\n"), 1)

    def test_no_difference(self) -> None:
        self.commit("--allow-empty")
        self.assertFalse(self.skips())

    def test_no_base(self) -> None:
        self.assertFalse(self.skips("no-such-commit", status=1))


if __name__ == "__main__":
    unittest.main()
