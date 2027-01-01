# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Run one tool on every test case with the options of the case. Usage: cases.py <tool> <output.json> [repeats]
Writes the results, and per case the lowest user+system time and the highest memory of the repeats."""

import json, os, re, resource, subprocess, sys, time
from pathlib import Path

tool, output, repeats = sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 1
root = Path("/home/user/code-scaling-analysis/tests/cases")
found = {}
for case in sorted(p for p in root.iterdir() if p.is_dir()):
    main = case / f"{case.name}.cpp"
    options = re.findall(r"^// OPTION: (\w+)=(.*?)\s*$", main.read_text(), re.M)
    files = [str(main)] + [str(case / v) for k, v in options if k == "source"]
    flags = [f"--{k}={v}" for k, v in options if k in ("partitioned", "bound")]
    standards = [v for k, v in options if k == "std"] or ["c++23"]
    entry: dict = {"cpu": 0.0, "kib": 0, "results": {}}
    for std in standards:
        best = float("inf")
        for _ in range(repeats):
            p = subprocess.Popen(
                [tool, "--json", *flags, *files, "--", f"-std={std}"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL
            )
            assert p.stdout
            text = p.stdout.read()
            _, status, usage = os.wait4(p.pid, 0)
            cpu = usage.ru_utime + usage.ru_stime
            best = min(best, cpu)
            entry["kib"] = max(entry["kib"], usage.ru_maxrss)
        entry["cpu"] += best
        entry["results"][std] = json.loads(text)
    found[case.name] = entry
json.dump(found, open(output, "w"))
print(
    f"{len(found)} cases, cpu {sum(e['cpu'] for e in found.values()):.1f} s, largest memory {max(e['kib'] for e in found.values()) / 1024:.0f} MiB"
)
