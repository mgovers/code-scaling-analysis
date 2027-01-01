# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""CPU time inside the analysis itself, without parsing: both tools with a timer around Consumer::HandleTranslationUnit
(analysis_timer.diff). Lowest of 5 runs per test case; the tools take turns, 3 cases at a time."""

import re, subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

root = Path("/home/user/code-scaling-analysis/tests/cases")


def one(case):
    main = case / f"{case.name}.cpp"
    o = re.findall(r"^// OPTION: (\w+)=(.*?)\s*$", main.read_text(), re.M)
    files = [str(main)] + [str(case / v) for k, v in o if k == "source"]
    flags = [f"--{k}={v}" for k, v in o if k in ("partitioned", "bound")]
    std = ([v for k, v in o if k == "std"] or ["c++23"])[0]
    best = {}
    for _ in range(5):
        for t in ("main", "patch"):
            e = subprocess.run(
                [f"./timed-{t}", "--json", *flags, *files, "--", f"-std={std}"], capture_output=True, text=True
            ).stderr
            ms = sum(map(float, re.findall(r"ANALYSIS_MS (\S+)", e)))
            best[t] = min(best.get(t, 1e9), ms)
    return case.name, best


with ThreadPoolExecutor(3) as pool:
    rows = list(pool.map(one, sorted(p for p in root.iterdir() if p.is_dir())))
m, p = (sum(r[t] for _, r in rows) for t in ("main", "patch"))
print(f"{len(rows)} cases: {m:.0f} ms -> {p:.0f} ms, {p / m - 1:+.1%}")
for n, r in sorted(rows, key=lambda x: x[1]["main"] - x[1]["patch"])[:8]:
    print(f"  {n}: {r['main']:.1f} -> {r['patch']:.1f} ms")
