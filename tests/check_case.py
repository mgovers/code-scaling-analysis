# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Run csa-complexity on a test case and compare against its `// CHECK: <function> <big-O>` comments.

Usage: check_case.py <csa-complexity> <build-dir> <case.cpp>

A function name matches a template instantiation too (`f` matches `f<int>`), and `@<line>` in a symbol is
normalized to `@N`. Every CHECK must be satisfied; functions without CHECK are ignored.
"""

import json
import re
import subprocess
import sys
from pathlib import Path


def main() -> int:
    tool, build_dir, case_file = sys.argv[1], sys.argv[2], Path(sys.argv[3])
    expected = re.findall(r"^// CHECK: (.+?) (O\(.*\))\s*$", case_file.read_text(), flags=re.MULTILINE)
    if not expected:
        print(f"{case_file}: no CHECK lines", file=sys.stderr)
        return 2

    proc = subprocess.run(
        [tool, "--json", "--hide-diagnostics", "-p", build_dir, str(case_file)], capture_output=True, text=True
    )
    if proc.returncode != 0:
        print(proc.stderr, file=sys.stderr)
        return 2
    actual = json.loads(proc.stdout)

    failures = 0
    for name, big_o in expected:
        candidates = [f for f in actual if f["function"] == name or f["function"].startswith(name + "<")]
        got = [re.sub(r"@\d+", "@N", f["big_o"]) for f in candidates]
        if big_o not in got:
            failures += 1
            print(f"FAIL {name}: expected {big_o}, got {got or 'function not found'}")
    print(f"{case_file.name}: {len(expected) - failures}/{len(expected)} checks passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
