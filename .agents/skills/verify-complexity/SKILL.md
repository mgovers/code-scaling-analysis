---
# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0
name: verify-complexity
description: Check a predicted complexity against measurements, by running a function at growing input sizes and counting operations. Use when asked to measure or benchmark a prediction, for code that may be built and run.
---

# Check a prediction against measurements

Only do this for code that the user is willing to build and run.

1. **Write down the prediction** and the correct answer that you expect, before you measure.
2. **Relate the symbols to inputs that you can control:** which argument or data structure sets `count(x)` or `total(x)`?
   If two sizes always grow together in your inputs, you cannot tell them apart. Vary them one at a time.
3. **Count operations, not time.** Add counters to a copy of the function, in the innermost loops and in the operations that
   the prediction counts. Check that the copy gives the same output as the original. Time is only a second opinion: caches,
   vectorization and small inputs distort it.
4. **Choose inputs that can reach the worst case,** and also typical ones. The prediction is meant as an upper bound,
   except for recursive functions, so typical inputs may grow more slowly. That does not make it wrong.
5. **Measure at five or more sizes,** each about twice the one before, and over a factor of at least 100 if you can.
6. **Compare the growth.** Divide the count by the prediction: for a correct and tight bound, that ratio settles at a
   constant. A ratio that keeps growing means that the prediction is too low, which is a bug in the analysis. One that keeps
   shrinking means that the bound is loose, or that the inputs do not reach the worst case.
7. **Be careful with fitted exponents.** `n*log(n)` looks like `n^1.1` over a small range. Give the range of sizes with
   every exponent.

Report the prediction, the inputs, a table of sizes, counts and ratios, and the conclusion. If the prediction is too low, add
the smallest function that shows it with the `add-test-case` skill.
