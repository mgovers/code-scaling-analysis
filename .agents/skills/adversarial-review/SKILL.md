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

1. **Get the change and its base,** and a build of both with the same build type. In the worktree of each build, check that
   `git rev-parse HEAD` is the commit, that `git status` is clean, and that building again has nothing to do. Build them
   yourself if not. Read the code, not only its description.
2. **Attack the assumptions.** For every rule in the code, ask which valid C++ satisfies the condition but breaks the
   conclusion. Use the kinds of trap below, and look beyond them: many errors were of a new kind. Write your own inputs. A
   few that really differ say more than many that are nearly identical.
3. **Look for what got lost:** ordinary code that had a right result and no longer has one. Try data that is not `const`,
   smart pointers, loops that only read, and swaps of elements.
4. **Check the tests.** Work out the expected answers by hand: a wrong one protects a bug. Break a rule in a copy of the
   code to see whether a test notices.
5. **Reproduce every finding** with a small file: the command, the actual result, the correct result and why. Compare with
   the base to see whether it is new. Mark a finding that you could not run as unconfirmed, and drop it if you disprove it.
6. **Limit experiments** in time and memory (`timeout`, `ulimit -v`).

Work in `tmp/`, and do not change the code under review.

## Kinds of trap

1. **Changes in between:** the body changes the bound, the index, the row or the container, itself or through a call; a
   parameter that is changed before it is passed on.
2. **Another name for the same thing:** references, pointers, iterators, captures, elements that hold a reference.
3. **One name for different things:** members of different objects, shadowed names, the same name in another file.
4. **Look-alikes:** an own `size`, `min`, `swap` or `subspan` that does something else.
5. **Which function runs:** overloads, constructors, specializations, operators of an enum, virtual functions, function
   pointers.
6. **Functions given to the library:** comparators, hashes, deleters and lambdas with a cost, a state or a side effect.
7. **Code that is easy to miss at a call:** arguments that are expressions, default arguments, conversions, copies,
   temporaries, destructors.
8. **Conversions:** to a base, a bit-field, a narrower or an unsigned type.
9. **`const` that is only shallow,** `mutable` members, `static` variables.
10. **Templates:** packs, generic lambdas, `if constexpr`, several instantiations of one function.
11. **Loops:** counting down, other steps, several conditions, a start equal to the bound, `do`, `break`, exceptions.
12. **Parts of a whole:** visited twice, overlapping, chosen through another array, a start before the first part.
13. **A refusal that falls through:** another rule takes over what this one refused, or an inner loop profits from it.
14. **Memory of earlier functions:** a remembered answer that depends on where it was computed, recursion.
15. **Size of the input:** deeply nested types, long sums, many overloads: a crash, a hang or much more time.

## The bar for "do not merge"

Set before the review; if you change it afterwards, say so. Each of these blocks, with a concrete input:

- a result that is too low without a sign, where the base was right or gave one. A sign is `unknown(...)`, `iter@N`, or a
  note that names what is missing;
- a crash, a hang or a clear slowdown that the base does not have;
- ordinary code that loses its right result, unless the change says so and gives a reason;
- an expected answer that is wrong, or a test that does not test what its comment says.

What the base gets wrong too does not block: it becomes a known gap with a test. An error that only occurs in a version
before C++23 does not block either, unless the result is too low without a sign: list it.

## Report

First the verdict, **merge** or **do not merge**, with the commit that you reviewed. Then the findings, most serious first,
with file and line, the reproduction and the likely cause; what you checked and found correct; what you did not cover; and
whether a clearly simpler rule would do.
