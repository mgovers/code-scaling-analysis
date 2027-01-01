<!--
SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>

SPDX-License-Identifier: MPL-2.0
-->

# EXPERIMENT, never merged: analyzing the bodies of libstdc++ algorithms

The change in `src/complexity/calls.cppm` is throwaway code. Measured with Clang 23.1.8, libstdc++ 15.2.0 (20260226), C++23
and release builds, from `main` at 2706aed.

**Verdict against the limits: against the direction.** 0 of the 16 algorithms are right, or only miss `iter@N`, for all
their element types. The limit for "against" is 6 or fewer.

That count depends on one cause, names such as `__find_if::__first->c`, which every algorithm but `fill`, `copy`, `move`, `equal` and `sort`
has as its only failure. The same calls to loops written by hand have it too. Without counting it, 11 of 16 pass: undecided.

| cause | of 48 calls | also in a loop by hand |
|---|---|---|
| none: only `iter@N` is missing | 21 | yes |
| the name of the element means nothing to the caller | 15 | yes |
| the size of the loop has a name from the library, without a sign (`fill`, `equal`) | 5 | no |
| `__builtin_memmove`, `__builtin_memcmp` (`copy`, `move`, `equal` of `int`) | 3 | no |
| `sort`: recursion, heap loops, and `memmove` for 2 of the 3 | 3 | not tried |
| the assignment of `std::string` is left out (`copy`; also `fill`, counted above) | 1 | yes |

- No result of the 48 calls is too low without a sign. In `extra.cpp`, 4 are, as soon as `iter@N` is filled in: `std::less<>`,
  `std::equal_to<>` and `std::plus<>` on an enum with slow operators, because a list says that they are constant.
  `without_lists.diff` follows their bodies instead, which gives the right factor in all 4, but marks most results as
  incomplete: Clang gives `std::move` no body.
- Test cases: of 1806 complete results, 110 become incomplete (63 only by `iter@N`). None became too low without a sign.
- Time: +1.2% for the whole tool, +4.8% for the analysis without parsing. Memory: the same.

## Files

- `algorithms.cpp`: the 48 calls with the right answers, from before the first run. `-DOWN` uses loops written by hand.
- `extra.cpp`, `low.cpp`: more attempts to get a result that is too low.
- `without_lists.diff`, `analysis_timer.diff`: changes on top of the patch, for the two other builds.
- `results/`: what the tools gave. In `algorithms.txt` and `extra.txt`: `main`, the patch, and the patch without the lists.
- `*.py`: the scripts. They expect the tools next to them as `csa-main`, `csa-patch`, `timed-main` and `timed-patch`.
