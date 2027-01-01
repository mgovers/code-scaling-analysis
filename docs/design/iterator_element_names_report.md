<!--
SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>

SPDX-License-Identifier: MPL-2.0
-->

# EXPERIMENT, NEVER MERGED: report on names of elements behind an iterator parameter

**Verdict: the three limits are met, but the design is not ready.** The second round of the spar found two new kinds of holes.

| limit, set before | result (ran) | met |
|---|---|---|
| 5 of 7 algorithms get a name that the caller understands | 7 of 7; 3 have the exact `total`, 3 the right `max`, `move` is too high | yes |
| no result of a test case too low without a sign | 4 existing results changed, none too low (by reasoning); 119 of 119 tests pass | yes |
| at most 10% slower | standard headers +1.6%; test cases between -0.5% and +0.2% | yes |

The second limit only covers the test cases, and is too weak next to this result: the spar wrote valid code that is too low
without a sign. An early build did break it (`call_base_pointer`); the test suite caught that, and I repaired it.

## Lemma
A name in a function stands for objects: (the region where the iterator started, the path to the part, the moment).
- **Largest**, `max(v[...].c)` per step: the iterator only moves from its start (M1), gives a stored element of the same type
  (M2), the path is by value (M3), and nothing that the name is about changes from the start of each function on (S).
- **All together**, `total(v[...].c)`: also one direction without going back (O1), and no element changes places (O2).
- **Neither:** it keeps a name of its own, or gets a sign.

Missing, found in round 2: S must cover the *whole printed expression*, and a `total` must add `max(0, x)`.

## Today, and what one rule could replace (read and ran)
A container parameter gets its name in `argumentsSize`, a range-based loop in `elementName`, and an iterator in the function
itself is followed by `Origin`. An iterator parameter that moves gets none of them. "Where did it start" can replace the
naming of moved parameters and of iterators that are local in a helper, later also `elementName` and `pointee`.

## Experiment (ran; right answers by hand first)
Struct with a container; N is the number of steps, printed as `iter@N`. Nested vectors give the same with `v`; `int` stays `N`.

| algorithm | right | before | after |
|---|---|---|---|
| `find`, `find_if`, `count_if` | `N + total(v[...].c)` | `N*count(find::first->c)` | right |
| `max_element` | `N*max(v[...].c)` | `N*count(max_element::best->c)` | right |
| `lower_bound` | `N*max(v[...].c)` | `N*count(lower_bound::mid->c)` | right |
| `unique` | `N*max(v[...].c)` | `N*count(move(...).c) + N*count(unique::result->c)` | right, with a sign |
| `move` | `N + total(v[...].c)` | `N*count(move(...).c)` | `N*max(v[...].c)`, with a sign |

Traps: another container gives the sum of both; `first` and `last` of different containers use where the moving one started;
`begin() + k`, reversed, a pointer into an array and a call in a loop are right; `p = p->next`, a base class and a view keep
their own name; a changed container gets a sign. Nested iterators give a product that is too high (recorded as XFAIL).

## Spar
- **Round 1, refuted:** the container gets other contents before or during the call. Repaired with S. I stopped round 2 once,
  because my build marked almost everything, and let the same agent continue on a corrected build.
- **Round 2, refuted, new:** `n = n->next; f(n->v.begin(), n->v.end())` is named after the old `n`. A `total` of {m, -m, ...}
  is 0. I reran both, and a change in a destructor and `v[0] = big; num(&v[0], ...)`: all without a sign.
- **Round 2, known kind:** member initializers, default arguments, overriders, `int &`, recursion. 7 of 15 ordinary functions
  get a sign without need, and bounds such as `n / f->w` lost a complete result. None of this is repaired.
- **Shared cause:** a printed name is an expression that is read at the start, but the lemma is about objects at a step. The
  code looks for changes it knows, and takes the rest as safe. It must be the other way around, in one place.

## Designs and advice (sizes of B and C are estimates)
- **A, rule at the call** (the experiment): 7 files, +452 lines, about 100 more to repair. Leaves out views, `&x`, `while` for `total`.
- **B, sizes as structure** (from the lemma: region, path, moment, steps): 10 to 12 files, 800 to 1200 lines. Leaves out views.
- **C, analyze a helper again per call:** 300 to 500 lines. Leaves out recursion; may pass the limit of 10%, and needs S too.

**Advice: do not build A. Aim for B, in steps.** First pull request: only the proof that an expression keeps its meaning, with
"may change" as its default, for names that exist today. It is 150 to 250 lines; its tests are in section 6 of the design. No
spar has seen it. `iter@N` fits B later, as the size of the region between two starts.

## Not checked, and errors on the way
Not checked: the first pull request as a build, a large code base, libc++, clang-tidy, sanitizers on the tool, and measured
counts of the seven algorithms. Errors that the base also has: a changed pointer before a range-based loop, and a `total` of negative numbers; the
rest is in section 7 of `docs/design/iterator_element_names.md`. All is committed on `claude/exciting-cannon-ky37kh`, not pushed.

Ready for the safety check, no answer needed yet
