---
# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0
name: add-test-case
description: Add a test case for the complexity analysis, either for behavior that works or for a known gap. Use when a result is wrong, when a new code pattern should be covered, or together with a change to the analysis.
---

# Add a test case

1. **Reduce the pattern** to the smallest function that shows it, in plain C++ with only standard headers. Write it
   yourself; do not copy code with another license.
2. **Work out the right answer by hand, before you run the tool.** Count how often the innermost statement runs, in terms
   of the inputs. Write the reasoning down in one or two sentences. If the answer depends on something the code does not
   show, say so in the comment or choose another example.
3. **Add a control:** a function that looks alike but needs a different answer, or one that works today and must keep working.
4. **Create** `tests/cases/<name>/<name>.cpp`, or extend a case that covers the same subject. Start with the license header
   and a comment that says what the case is about, then the expectations, one per line:

   ```cpp
   // CHECK: ex::works O(n)
   // XFAIL: ex::known_gap O(n^2)
   ```

   `CHECK` is an answer the tool gives, `XFAIL` the correct answer it does not give yet. The full format is described at the
   top of `tests/test_cases.cpp`.
5. **Run the tool on the file** and compare with your answer:

   ```bash
   tmp/build/src/complexity/csa-complexity tests/cases/<name>/<name>.cpp -- -std=c++23
   ```

   If they differ, find out which of the two is wrong. Change your answer only if you find the mistake in your reasoning.
   If the tool is wrong, use `XFAIL`. Never adjust the expected answer just because the tool prints something else.
6. **Run the tests and the hooks.** Check afterwards that the formatter left every expectation on its own line.
7. **Check that the test can fail:** change the expected answer for a moment and see the test fail.

Report the pattern, your answer with the reasoning, and what the tool gives.
