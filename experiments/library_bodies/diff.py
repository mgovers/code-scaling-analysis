# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Compare two outputs of cases.py. Usage: diff.py <old> <new> [--all]"""

import json, re, sys
from collections import Counter, defaultdict

a, b = (json.load(open(p)) for p in sys.argv[1:3])


def rows(run):
    out = {}
    for case, e in run.items():
        for std, results in e["results"].items():
            seen = Counter()
            for r in results:
                key = (case, std, r["file"].split("/")[-1], r["line"], r["function"], r["parameters"])
                seen[key] += 1
                out[key + (seen[key],)] = r
    return out


A, B = rows(a), rows(b)
assert A.keys() == B.keys(), (len(A.keys() - B.keys()), len(B.keys() - A.keys()))
kinds, lines = Counter(), defaultdict(list)
for k, x in A.items():
    y = B[k]
    same = (x["big_o"], x["incomplete"], x["not_counted"], x["recursive"]) == (
        y["big_o"],
        y["incomplete"],
        y["not_counted"],
        y["recursive"],
    )
    kind = (
        ("unchanged" if same else "changed")
        + ": "
        + ("incomplete" if x["incomplete"] else "complete")
        + " -> "
        + ("incomplete" if y["incomplete"] else "complete")
    )
    kinds[kind] += 1
    if not same:
        lines[kind].append(
            f"{k[0]}:{k[3]} {k[4][:60]} [{k[1]}]\n      old {x['big_o'][:150]} {x['not_counted']}\n      new {y['big_o'][:230]} {y['not_counted']}{' RECURSIVE' if y['recursive'] and not x['recursive'] else ''}"
        )
print(
    len(A),
    "results;",
    sum(not x["incomplete"] for x in A.values()),
    "complete in old,",
    sum(not x["incomplete"] for x in B.values()),
    "in new",
)
for kind, n in sorted(kinds.items()):
    print(n, kind)
only = [k for k in lines if k.endswith("-> complete")] if "--all" not in sys.argv else list(lines)
for kind in only:
    print("==", kind)
    print("\n".join(lines[kind]))
