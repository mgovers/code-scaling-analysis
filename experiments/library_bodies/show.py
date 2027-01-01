# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

"""Print the right answer next to the results of one or more tools. Usage: show.py <file.cpp> <json>..."""

import json, re, sys

right = dict(re.findall(r"// RIGHT: (\S+) (O\(.*\))$", open(sys.argv[1]).read(), re.M))
runs = [{r["source"]: r for r in json.load(open(p))} for p in sys.argv[2:]]
for name, answer in right.items():
    print(f"{name}\n    right   {answer}")
    for path, run in zip(sys.argv[2:], runs):
        r = run[name]
        left = [x for x in r["not_counted"]]
        print(
            f"    {path:10} {r['big_o']}{' RECURSIVE' if r['recursive'] else ''} {'incomplete' if r['incomplete'] else 'COMPLETE'}{' not counted: ' + ', '.join(left) if left else ''}"
        )
