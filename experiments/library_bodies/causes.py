# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""What else than iter@N is missing in the results that were complete and are not any more, and which have a lower degree."""

import contextlib
import io
import re
import sys
from collections import Counter

sys.argv = ["x", "cases-main.json", "cases-patch.json"]
with contextlib.redirect_stdout(io.StringIO()):
    from diff import A, B

foreign = re.compile(r"(?:__\w+|for_each|transform|accumulate)::|_M_impl|\*for_each|__\w+\.base")


def degree(r):
    return max((sum(f["exponent"] for f in t if not f["log"]) for t in r["terms"]), default=0)


causes, low = Counter(), []
for k, x in A.items():
    y = B[k]
    if x["big_o"] == y["big_o"] and x["incomplete"] == y["incomplete"] and x["not_counted"] == y["not_counted"]:
        continue
    if degree(y) < degree(x):
        low.append((k[0], k[3], k[4][:40], x["big_o"][:90], y["big_o"][:90], y["not_counted"]))
    if x["incomplete"] or not y["incomplete"]:
        continue
    c = []
    if y["recursive"]:
        c.append("recursion")
    if "unknown(__builtin_" in y["big_o"]:
        c.append("builtin")
    if re.search(r"unknown\((?!__builtin)", y["big_o"]):
        c.append("other unknown")
    if y["not_counted"]:
        c.append("left out")
    if foreign.search(y["big_o"]):
        c.append("foreign name")
    causes[" + ".join(c) or "only iter@N"] += 1
print(sum(causes.values()), dict(causes))
print("lower degree:", len(low))
[print("  ", *l) for l in low]
