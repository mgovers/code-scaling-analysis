<!--
SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>

SPDX-License-Identifier: MPL-2.0
-->

# EXPERIMENT, NEVER MERGED: names of elements behind an iterator parameter

## 1. General model (written before reading the analysis code)

One call of `f` runs an operation N times, on the objects `o_1 ... o_N`. Its cost is the sum over k of `size_k(o_k.c)`:
the size of the part `c` of that object *at the moment of step k*. In `f`, the name `count(first->c)` stands for a bound on
all those sizes. It is a statement about the *objects*, not about the variable `first`.

The caller knows objects by *region*: R(v) is the set of elements stored in `v` at the call. So the name in the callee must
be a pair (region, path), and the variable is only how the region is found. Let `first` get the region R at the call.

**Lemma.** For one operation on `(*p).path` in `f`:

- **Member.** If (M1) p only ever holds a value derived from iterator parameters with regions R_1..R_m, by copying and by
  moving along the sequence (`++ -- += -= + -`, `next`), (M2) dereferencing p gives a stored element, not a computed one and
  not one of another sequence, (M3) the path from the element is by value, and (M4) no part `.path` in R_1..R_m becomes
  larger than the largest was at the call, then each step costs at most `max(R_1.path) + ... + max(R_m.path)`.
  Reason: a pointer cannot leave its array, nor a library iterator its container, without undefined behavior.
- **Once.** If also (O1) the map k -> o_k hits each element at most b times in one call, b constant, and (O2) no part
  changes places during the call, then all steps together cost at most `b * total(R.path)`. Enough for O1: the loop moves p
  one way in every iteration, p is never set back, there is one region, and no other loop is around it in `f`.
- **Neither.** Otherwise the name stays one of its own, and it must be visible as such (marked) in every caller.

Consequences:

- `max` needs nothing about `last`, about order or about how often. It survives swaps and copies inside R; `total` does not.
- `best` in `max_element` has M but not O1: `count(v)*max(...)`.
- `v.begin() + k` and a reversed iterator have a subset or a permutation of R: both conclusions hold.
- `p = p->next`, `p = *pp`, `p = g(p)` lose M1. A transforming, generating or stream iterator loses M2.
- At the call, R is found from the argument: this needs a proof that the argument is an iterator into `v` *now*. That is
  the proof of the names fix part 2, for the caller's side.
- A call inside a loop: if R depends on the loop (`f(rows[i].begin(), rows[i].end())`), both names are names of the row, and
  are treated like any size that varies. If it does not, `total(R.path)` is a constant of that loop.
- Recursion: R of the parameter maps to R of the parameter; what does not is a region of its own.

## 2. Time: what the first round of the spar changed

The lemma bounds the sizes *at the call*. A printed name is read *at the start of the function that prints it*. Between
the two, a container can get other contents (`v.swap(w)`, `v[0].c = std::move(big)`), while every iterator stays where it
is. So the lemma needs one more condition, which also replaces M4 and the "during the call" of O2:

- **Still (S).** In every function that the name passes through, from its start to the last step, no container or element
  that the name can be about changes, by any name. If that is not proven, the result says so.

A name is a triple then: a region, a path, and a time, and S is what makes the time irrelevant.

## 3. Conditions as the experiment checks them

A name of an element behind an iterator gets a flag, `Name::isReach`: "any element that this iterator can get to", instead
of "the one that it is at". Only such a name may be filled in for an iterator that moves, and only from where it *started*.
A second flag, `Name::isTimed`, stays with the name in all callers, so that each of them checks S.

| condition | proof in the experiment |
|---|---|
| M1, stays inside | `Origin` of the names fix part 2, which now collects where an iterator can have started (`iteratorStarts`): containers, and parameters by value. Every assigned value has to have a start as well. Otherwise the name stays `f::first->c`. |
| M2, a stored element | the iterator is a pointer or of a class that `visitsOf` lists as `elements`; what it is converted to has the same element type (not a base class); the container owns its elements (`ownsElements`, an array, or a class whose `begin()` and `end()` are those of such a member), so no `span` or `string_view` |
| M3, the path | the printed path after `*p`, `p->` or `p[...]` is kept as it is; what it goes through is as today |
| S, still | `mayChangeElements`, for the function with the iterator and for each caller: a list of what only reads or moves, also in functions that it calls. If that is not proven, the name is still given, but the result lists `(changes of elements behind an iterator)` and is incomplete |
| O1, once | a `for` with `++p` or `--p` as a step, and `courseOf` says that each iteration has another one |
| O2, same places | `mayChangeElements` for the loop, and `Walk::isKept` as for a local iterator |

If several starts are possible, their sizes are added. `max(v)` is used for `*p`, and `max(v[...].c)` for `p->c`.

At a call, each argument for the parameter is looked up with the same function, so a name can go through several calls. If
the argument has no proven start, such as `&x`, `s.data()` of a view or `node->next`, the name stays one of its own.

## 4. What the second round of the spar found: the design is not ready

Two new kinds, both holes in the lemma itself. Everything here is valid C++. `fst` is a `while` loop over `[f, l)` that uses
each `f->c`; `num` is a `for` loop that counts up to each `*f`.

```cpp
// N1: the way to the container changes, and no container does
V const *gp; V const gb; void sel() { gp = &gb; }
long u1() { sel(); return fst(gp->begin(), gp->end()); }                            // iter*max(gp[...][...].c)
long u6(Nd const *n) { n = n->next; return fst(n->v.begin(), n->v.end()); }         // iter*max(n->v[...].c)
// N2: {m, -m, m, -m, ...} has the total 0, and costs m for half of the elements
long n1(std::vector<int> const &v) { return num(v.data(), v.data() + v.size()); }   // total(v) + ...
```

- **N1.** S asks that no container or element changes. It has to ask this of the *whole expression* that is printed: each
  variable, pointer and index on the way to the container as well.
- **N2.** A step costs `max(0, x)`, so the sum of `x` is no bound. This needs a name for the sum of the positive parts, or a
  proof that the numbers are not negative. Range-based loops have the same gap today (`total(v)`).

The others are of a kind that was known, a change that `mayChangeElements` does not see: destructors, initializers of
members, default arguments, overriders of a virtual function, `std::invoke`, a recursion of which the answer is stored
while it is in progress, and numbers that change through an `int &`. In `v[0] = big; num(&v[0], &v[0] + v.size())`,
`walkerOf` makes `total(f)`, the older `argumentsSize` fills in `&v[...]`, and nobody asks S.

**Shared cause.** A printed name is an expression that is read at the start of a function, while the lemma is about objects
at the moment of a step. That both are the same has to be proven for the whole expression. The experiment instead looks for
changes that it knows, in one of the places that make names, and takes the rest as safe. What is needed:

1. S over the whole expression, with "may change" as the default and a list of what is proven harmless.
2. Asked at the one place where a name is made or replaced, so that no rule can go around it.

The price is known in part: the sign already appears in 7 of the 15 small ordinary functions that the spar wrote.

## 5. Designs

| | A. Rule at the call | B. Sizes as structure | C. Analyze again per call |
|---|---|---|---|
| idea | the experiment: start of an iterator, and flags on the name | a size is (region, path, moment, which steps), text only when printing | a helper is analyzed with its arguments filled in |
| size | measured: 7 files, +452 lines; about 100 more to repair S (estimate) | 10 to 12 files, 800 to 1200 lines (estimate) | 3 to 5 files, 300 to 500 lines (estimate) |
| replaces | nothing yet; can take over the iterator part of `argumentsSize` | `elementName`, `pointee`, `Origin`, `isReach`, `isTimed`, comparisons of text | much of `inCallerTerms` |
| leaves out | once in a `while` loop, `&x`, views, products of an inner call, moved elements | views and generated elements | recursion, calls through a pointer; the same changes need proof |
| risk | rules that do not ask S | a large change of all names at once | time grows with the depth of calls; the limit of 10% is not safe |

Advice: B is the goal, since both rounds failed on the same thing: a text has no moment and no region. Its first step is the
proof S for a whole expression, which is useful without B and without new names.

## 6. First pull request

*As it was given to the spar* (refuted by N1): the largest element only, M1 to M3 and S.

*Instead* (not reviewed by a spar, and not built): only the proof, as a function `keepsMeaning(expression, body)` with "may
change" as its default, applied to names that the tool prints today. Estimate: 150 to 250 lines in `changes.cppm` and
`calls.cppm`. Tests: `u1`, `u6` and `n1` from above, a destructor, a member initializer, a default argument, an overrider,
`v[0].c.swap(big)` before the call, `v.swap(w)`, `n = n->next` before a range-based loop (today `count(n->v)`), and ten ordinary
functions that must not get the sign. Only after that the largest element, and then once.

## 7. Errors found on the way, not repaired

- A change before a loop or a call is not seen in code with a container parameter or a range-based loop either.
- `total` of numbers that can be negative (N2).
- `to = std::move(from)` gave the name `move(...).c`; `p->c` of a container gave `w->c`; iterators that are local in a
  helper leak as `f_it::it->c`; a size that varies per row is named after the loop variable of the caller, `total(x[...].c)`.
- The end of a pointer range is printed as a size: `v.data(...) + v.size(...)`.
- `return it` in a loop stops the proof of once.
- Recursion that swaps its iterators leaves out the other container.
- New in the experiment: `n / f->w`, `f->n % 7` and `*(f - j)` as a bound in the loop lost a complete result.
