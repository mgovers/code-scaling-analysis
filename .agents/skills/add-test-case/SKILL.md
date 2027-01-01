---
# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0
name: add-test-case
description: Add a test case for the complexity analysis, either for behavior that works or for a known gap. Use to record a wrong result as a known gap, to cover a new code pattern, or together with a change to the analysis.
---

# Add a test case

1. **Reduce the pattern** to the smallest function that shows it, in plain C++ with only standard headers. Write it
   yourself; do not copy code with another license.
2. **Work out the right answer by hand, before you run the tool.** Count how often the innermost statement runs, in
   terms of the inputs. Write the reasoning down in one or two sentences. If the answer depends on something the code
   does not show, say so in the comment or choose another example. Spell sizes like the tool does: `n` for a parameter,
   `count(v)` for the length of `v`, `total(...)` for a sum over parts (see *Reading the results* in the README). Take
   only the names from its output, not the answer.
3. **Add a control:** a function that looks alike but needs a different answer, or one that works today and must keep
   working.
4. **Create** `tests/cases/<name>/<name>.cpp`, or extend a case that covers the same subject. Start with the license
   header and a comment that says what the case is about, then an empty comment line, then the expectations, one per
   line. Without the empty line, the formatter can merge them into the text:

   ```cpp
   // What the case is about, and why these are the right answers.
   //
   // CHECK: ex::works O(n) complete
   // XFAIL: ex::known_gap O(n^2)
   ```

   `CHECK` is an answer the tool gives, `XFAIL` the correct answer it does not give yet. `complete` after the answer
   expects that nothing is missing from the result, and `incomplete` that it is marked. Add one of them if the case is
   about something that could be left out without a sign. The full format is described at the top of
   `tests/test_cases.cpp`.

   Use `ACCIDENTAL` instead of `CHECK` if the answer is only right because two errors of the analysis cancel out. Say
   which two in a comment above the line, with an empty comment line between. When it fails later, *Tests* in
   `CONTRIBUTING.md` says whether it becomes an `XFAIL` or the change is wrong.
5. **Run the tool on the file** and compare with your answer:

   ```bash
   tmp/build/src/complexity/csa-complexity tests/cases/<name>/<name>.cpp -- -std=c++23
   ```

   If they differ, find out which of the two is wrong. Change your answer only if you find the mistake in your
   reasoning. If the tool is wrong, use `XFAIL`. Never adjust the expected answer just because the tool prints something
   else.
6. **Run the tests and the hooks.** `git add` the new file first: the hooks skip files that git does not track. Then run
   `uv run pre-commit run --all-files`, and check that every expectation is still on its own line.
7. **Check that the test can fail.** For a `CHECK` or `ACCIDENTAL`, change the answer for a moment. For an `XFAIL`, put
   in what the tool gives now: the test must then ask to turn it into a `CHECK`. An `XFAIL` with a misspelled size never
   fails, also not once the gap is closed.

Report the pattern, your answer with the reasoning, and what the tool gives.
