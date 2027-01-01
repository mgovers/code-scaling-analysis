# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""CPU time and memory per test case: the tools take turns, the lowest of the repeats counts. Each of 3 processes takes a third of the cases."""

import json, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

REPEATS = 3
root = Path("/home/user/code-scaling-analysis/tests/cases")


def measure(cmd):
    p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    _, _, u = os.wait4(p.pid, 0)
    return u.ru_utime + u.ru_stime, u.ru_maxrss / 1024


def shard(cases):
    out = {}
    for case in cases:
        main = case if case.is_file() else case / f"{case.name}.cpp"
        options = re.findall(r"^// OPTION: (\w+)=(.*?)\s*$", main.read_text(), re.M)
        files = [str(main)] + [str(case / v) for k, v in options if k == "source"]
        flags = [f"--{k}={v}" for k, v in options if k in ("partitioned", "bound")]
        std = "-std=" + ([v for k, v in options if k == "std"] or ["c++23"])[0]
        commands = {t: [f"./csa-{t}", "--json", *flags, *files, "--", std] for t in ("main", "patch")}
        commands["parse"] = ["clang++", "-fsyntax-only", "-w", std, *files]
        runs = {t: [] for t in commands}
        for _ in range(REPEATS):
            for t, c in commands.items():
                runs[t].append(measure(c))
        out[case.name] = {t: (min(r[0] for r in v), max(r[1] for r in v)) for t, v in runs.items()}
    return out


cases = sorted(p for p in root.iterdir() if p.is_dir()) if len(sys.argv) < 2 else [Path(a) for a in sys.argv[1:]]
with ThreadPoolExecutor(3) as pool:
    result = {k: v for part in pool.map(shard, [cases[i::3] for i in range(3)]) for k, v in part.items()}
total = {t: sum(r[t][0] for r in result.values()) for t in ("main", "patch", "parse")}
print(
    len(result),
    "files; CPU s:",
    {t: round(v, 2) for t, v in total.items()},
    f"patch/main {total['patch'] / total['main'] - 1:+.1%}, without parsing {(total['patch'] - total['parse']) / (total['main'] - total['parse']) - 1:+.1%}",
)
print("largest memory MiB:", {t: round(max(r[t][1] for r in result.values())) for t in ("main", "patch")})
worst = sorted(result.items(), key=lambda kv: -kv[1]["patch"][0] / kv[1]["main"][0])[:5]
print(
    "largest growth:",
    [(k, f"{v['patch'][0] / v['main'][0] - 1:+.0%}", f"{v['patch'][1] - v['main'][1]:+.0f} MiB") for k, v in worst],
)
