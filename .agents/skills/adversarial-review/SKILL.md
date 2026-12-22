---
# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0
name: adversarial-review
description: Review csa-complexity's analysis, or a change to it, by trying to prove it wrong. Use before merging a change to the cost model, or when asked for a critical review of correctness.
---

# Review by trying to break it

The most harmful error is a result that is too low without any sign of it. Look for that first. If you wrote the code under
review, say so: a reviewer who did not is better.

1. **Get the change and its base,** and build both. Read the code, not only its description.
2. **Attack the assumptions.** For every rule in the code, ask which valid C++ satisfies the condition but breaks the
   conclusion. Subjects that are worth trying:
   - loops: counting down, other steps, several conditions, `break`, bounds that change in the loop
   - parts of a whole: rows that are visited twice, overlap, or are chosen through another array
   - calls: arguments that are expressions, changed parameters, shadowed names, members of different objects, recursion
   - lambdas, function pointers, virtual functions, templates with different instantiations, constructors
   - anything remembered from an earlier function that depends on where it was computed
3. **Check the expected answers in the tests** by hand. A wrong one protects a bug.
4. **Reproduce every finding** with a small file: the command, the actual result, the correct result and why. Compare with
   the base to see whether it is new. Mark a finding that you could not run as unconfirmed, and drop it if you disprove it.
5. **Limit experiments** in time and memory (`timeout`, `ulimit -v`).

Do not change the code under review. Report the findings, most serious first, with file and line and the likely cause. Say
what you checked and found correct, what you did not cover, and whether the change can be merged.
