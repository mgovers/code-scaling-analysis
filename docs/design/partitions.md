<!--
SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>

SPDX-License-Identifier: MPL-2.0
-->

# When loops over rows add up to `total(...)`

For whoever changes this part of the analysis. The [README](../../README.md#partitions-sparse-structures) explains the
notation, the hints and what a user has to know: which loops get no `total`, and when a result is too low.

A loop inside another one normally multiplies. If it walks a part of its own for each iteration of the enclosing loop, such
as a row of a sparse matrix, all iterations together walk `total(...)`, which is linear. Nothing in the result marks that
as an assumption, so it has to be proven. What is not proven is multiplied by the most that it can be, or is `iter@N`:
too high is accepted, too low is not.

## What has to be proven

**The enclosing loop never comes back to a part.**

- It is a `for` loop, a range-based one, or an algorithm that passes each element once. The variable of a `while` loop is
  not followed.
- A counter that the loop itself declares only goes up, or only down, with a step in every iteration. The
  index is that counter, plus or minus constants and variables that stay the same, and not converted to a short type.
- Or the loop goes through a container of the standard library, an array, or a class with the iterators of one, also with
  `views::zip` or `views::enumerate` and structured bindings, or views that leave out elements or reverse them. A range of
  numbers, such as `views::iota`, counts as a counter. A view or iterator that is not known can give the same element
  twice, as `views::repeat` does.

**The part is stored in another place for each iteration, and stays as it is.**

- It is an element of a container or array, a member of one, what is between two of them, or what a function returns that
  does nothing else than select it. A computed bound, such as `j < i`, is no part: those add up to a triangle.
- It is not looked up in a map by a key: different numbers can be the same key. A loop that goes through the map itself is
  fine.
- What the loop is seen to do with that place leaves the sizes alone, such as reading it or writing the elements of a row.
  That is a list of what is safe, so an unknown use counts as a change. But it only has the uses of the place under the
  name that the loop walks it by, and only those inside the loops. The README lists the known ways to miss a change.
- The bound names the variable of the enclosing loop itself. An end or row that gets a name first
  (`auto const &row = rows[i];`) is not recognized.

A range class of the analyzed code, such as `IndexRange{indptr[g], indptr[g + 1]}`, is a row if its code shows that it goes
from the one to the other: the constructor only stores its arguments, or passes them to a `std::ranges::iota_view` that the
class derives from, and `begin()` and `end()` only return them, as a pointer or in an iterator that holds one number and adds
one to it.

## Rows in rows

Two things can be proven about a part, and a loop inside it normally needs the stronger one:

- **Its size is stored.** The sizes add up, but two iterations can walk the same thing: from 0 to `a[i]`, every iteration
  starts at the same place. This loop gets `total(a[...])`. What it walks can come back, so rows inside it are multiplied,
  unless the enclosing loop selects them as well: `b[j]` comes back, `planes[i][j]` does not.
- **It is also apart from all others:** from `row[i]` to `row[i + 1]`, or a stored element. Then rows inside it add up too.

A part that is walked inside another part of the same iteration gets `max(...)`: the longest row, for every element. Only
the loop that the parts belong to turns them into a total. Any other loop around it repeats the whole walk, and
multiplies, unless it walks a part of its own there each time, apart from all others: the rows of one plane after another.

## What is taken for granted

- In a template that is not instantiated, most calls are not known, so nothing counts as a change of the rows. Its
  result is marked as incomplete.
- A `const` member function without arguments gives the same thing each time, if its body is not visible.
- A hint with `--partitioned` replaces the proof for the bound of a loop, also where the analysis would have found that it
  does not hold. For a range that an algorithm or a function gets, a change of the element that is seen still counts. In a
  sort, a hinted part is `max(...)`, not `total(...)`.

## Test cases

- [proven_partitions](../../tests/cases/proven_partitions): each condition, with loops that look alike but break it
- [rows_changed_in_loop](../../tests/cases/rows_changed_in_loop): changes of the rows that are not seen, and loops that must
  keep their total
- [loop_spellings](../../tests/cases/loop_spellings): ways to write the same loop, also those that get no total yet
- [triangular_loops](../../tests/cases/triangular_loops): bounds that are computed
- [index_ranges](../../tests/cases/index_ranges): range classes
- [repeated_partitions](../../tests/cases/repeated_partitions): `max(...)`, and loops around a walk
- [partitioned](../../tests/cases/partitioned), [hinted](../../tests/cases/hinted) and
  [unhinted](../../tests/cases/unhinted): the basic forms, with and without a hint
- [hinted_sorts](../../tests/cases/hinted_sorts): parts that a sort walks

## Decisions

- **2026-12-10: every bound that names the variable of an enclosing loop is a part.** Reverted on 2026-12-29: triangles, and
  rows that are walked again because the counter is set back, were called linear without a sign.
- **2026-12-10: `--partitioned` for what the code does not show,** such as rows that are looked up through another array. It
  stays: whether those are all different is a fact about the data.
- **2026-12-22: a loop to `n + a[i]` is not a part.** It visits more than its own part, so what is inside it is repeated for
  every row.
- **2026-12-22: parts that a comparison of a sort walks do not add up.** The sort comes back to its elements, so each time
  it is at most the largest part.
- **2026-12-29: only what is proven is a part.** This replaces the first rule. It lists what is safe and not what is
  wrong, because a forgotten form then gives a result that is too high instead of too low. Real rows that are not recognized,
  such as those from a function with an `assert`, are the accepted price.
- **2026-12-29: rows behind different pointers count as different.** They can be the same ones, and the result is then too
  low. This is a known gap, with an `XFAIL` in `proven_partitions`.
- **2026-12-30: a change of the rows that is not seen stays a known gap,** with examples as `XFAIL` in
  `rows_changed_in_loop`. An attempt that also looked at the name of the container was stopped: it missed other ways to
  change the rows, and ordinary loops lost their total, such as one over all pairs of rows. The cause is shared with
  counters and sizes: each looks at what can change in its own way.
