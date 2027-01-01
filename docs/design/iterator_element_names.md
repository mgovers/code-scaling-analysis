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
