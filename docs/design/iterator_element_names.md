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

## 4. First pull request

Only the largest element: M1 to M3 and S, without `total`. It adds the two flags, `iteratorStarts`, `elementsSize` at the
place where a cost gets the terms of the caller, and `mayChangeElements`. Once (O1, O2) is the second one.
