<!-- SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>

SPDX-License-Identifier: MPL-2.0 -->

# code-scaling-analysis
A tool to analyze the scaling of source code

## Complexity analysis (prototype)

`csa-complexity` (`src/complexity`) is a Clang LibTooling tool that estimates the pre-optimization complexity of
functions from the AST, as a symbolic polynomial in loop/range sizes. Input that does not fully compile is analyzed as
far as Clang's error recovery allows.

Building needs [uv](https://docs.astral.sh/uv/) and LLVM/Clang 23 with development files, with its `clang++` on the
`PATH`. [CONTRIBUTING.md](CONTRIBUTING.md) has the details, and how to change the tool.

```bash
uv sync
uv run cmake --preset default
uv run cmake --build --preset default --target csa-complexity
tmp/build/src/complexity/csa-complexity tests/cli/unknown.cpp -- -std=c++23
```

```text
.../tests/cli/unknown.cpp:12: solve_all
    cost  = n*unknown(lib::solve) + 4*n + 1
    class = at least linear O(n*unknown(lib::solve))
.../tests/cli/unknown.cpp:18: copy
    cost  = 3
    class = at least constant O(1)
    not counted = std::vector::vector
.../tests/cli/unknown.cpp:20: sum
    cost  = 5*n + 2
    class = linear O(n)
```

`at least` means that a part of the cost is [not known](#what-is-not-known). `--path-filter=<part of a path>` also analyzes
functions in other files, such as headers, and `--json` prints data for other programs.

[SECURITY.md](SECURITY.md) says which input the tool trusts.

### Reading the results

Symbols are printed from the code: `count(X)` is the length of a range `X`, `total(X)` and `max(X)` the sum and maximum
of the parts of a [partition](#partitions-sparse-structures), `iter@N` the unknown iteration count of the loop on line
`N`, `log(...)` a logarithm. `unknown(f)` is what a call of `f` costs, see [below](#what-is-not-known).

`depth(f)` is how deep the recursion of `f` goes, which the analysis does not derive; `(recursive)` after the class
(`"recursive": true` in JSON) marks the recursive function itself, and not always its callers. Take these results as a
lower bound: the cost of one call is added to `depth(f)`, not multiplied by it, and a function that calls itself more
than once per level, which can be exponential in its depth, gets the same `depth(f)`.

Of a template, the instances that the analyzed files use are reported (`Solver<int>::call`). A member of a class template
is also reported as it is written (`Solver::call`), of which less is known, for each source file without an instance of it.
The same goes if it has an `if constexpr` or a pack expansion (`...`), because an instance can lack a part of that code. A
function template outside a class template is only reported as it is written if nothing uses it.

Symbols are shortened so generic code stays readable: contents of brackets become `...`, casts are dropped
(`static_cast<int>(n)` is `n`), a CRTP downcast of `this` (`*static_cast<Derived const *>(this)`) is named after the
type, template arguments and library namespaces (`boost::`, `detail::`, `iterators::`) are left out, and Boost Graph
Library iterator types are named after what they iterate (`csr_out_edge_iterator<...>` is `out_edges`). See
`tests/cases/normalized`. An argument that is converted to another class is a new object, which can have any size: it is
named after the parameter, as in `count(solve::matrix)`, unless the standard library defines that the size is the same.

`O(...)` keeps every term that no other term dominates: `n^2 + n` is `O(n^2)`, but `n_tree + n_cycle^2` stays as it
is, because which of the two is larger depends on the input.

### What is not known

A result shows most of what the analysis could not work out, instead of counting it as constant. The exceptions are at
the end of this section.

- **`unknown(f)`** is the cost of one call of `f`, if its body is not visible and it is not known to be constant: a
  function that is only declared, a function pointer or `std::function` (named after the variable,
  `unknown(apply::callback)`), a virtual function without a visible overrider, or a callable that an algorithm or the
  library calls. Constructors, destructors and operators count as well. It stands for the most expensive of all calls to
  functions of that name, so `O(n*unknown(f))` is a bound, however much the calls differ. If the body of a constructor
  or of a named callable is visible, but its cost depends on a size, it is unknown too: what that size is for the caller
  is not worked out yet.
- **`iter@N`** is a loop without a size that can be derived. What a loop compares its variable with is taken as its size
  only if every iteration moves the variable towards it, from a start that is not beyond it: a loop that counts up
  (`i < n`, `n > i`, `num_iter++ == max_iter`), or an iterator that goes to the end of its container. Loops that count
  down, multiply or divide their variable, follow a list, or repeat a search have no size yet. Neither has one to a
  number that is computed from the variable of an enclosing loop (`j < f(i)`), unless the most that it can be is known,
  as for `j < i`.
- **Library functions that are left out.** The bodies of functions in system headers, such as the standard library, are
  not analyzed. Some algorithms are modelled, and a list in `src/complexity/library.cppm` has the functions that are
  known to be constant. Any other one, such as resizing a vector, is left out of the cost, and listed separately. So are
  operations that depend on the parameters of a template that is not instantiated, and expressions with compile errors.
  The exception are views, `std::ranges::empty` and the like: what these cost depends on the range and on the function
  that they are given, so their bodies are followed. If all in there is constant, so is the call. If not, it is left out.
- **Functions in a view.** `rows | std::views::transform(f)` does not call `f`: what goes through the view does. Where that
  is a range-based `for`, `std::ranges::to` or a constructor with `std::from_range`, of a container of the standard library,
  and the view is written in it, `f` counts once per element. If the cost of `f` depends on a size, that is the size at the
  start, and the result lists `(f in std::ranges::views::transform, for sizes that change on the way)`: nothing checks that
  they stay the same. In all other cases, and for all other views, an `f` that is not constant is not counted, and listed as
  `(f in std::ranges::views::transform)`: if the view is stored, returned, given to an algorithm or behind another view, or
  if a default argument of `f` is not constant. If nothing in the function goes through the view, three costs of calling `f`
  are not listed: that of an `f` that is only converted to a function pointer, that of converting the element to the
  parameter of `f`, and that of an `f` in an adaptor made elsewhere, such as in a global variable.
- **Defaulted functions that nothing uses.** The compiler only writes the body of a function with `= default` if something
  uses the function. Without a body, its result lists `(code of an unused defaulted function)`, unless the function is
  trivial or deleted. A defaulted comparison is never trivial, also if it only compares numbers.

Fill in an unknown with a [hint](#bounds-in-graph-terms), spelled as the result prints it: `--bound
'unknown(lib::solve)=n^2'`.

A result with any of these is incomplete, and so is one with a recursion. The text output then says `at least` before
the class, and names the first few library functions under `not counted`. In JSON, `"incomplete"` is true or false,
`"unknown"` lists the symbols that stand for something unknown, and `"not_counted"` everything that is left out.

The class of an incomplete result is that of the known part: `O(n*unknown(f))` is `at least linear`, as if `f` were
constant, and `O(iter@5)` is `at least constant`. The function itself can be in a higher class. The known part is an
upper bound itself, so `at least linear` does not mean that the function cannot be faster: it means that filling in the
rest does not make this bound lower. In JSON, `"class"` is only the name, so do not use it without `"incomplete"`.

A result that is not incomplete is meant as an upper bound on how the cost grows, given the hints, which are not
checked. These are choices:

- Allocating memory, taking a lock and adding to the end of a vector count as constant.
- Copying a vector, string, deque, list, map or set costs its number of elements, and one in another one also the
  elements in those. That is only so if all code that runs is from the library, and copying an element is constant, and
  only for these:
  - a copy constructor;
  - an assignment to a vector or string, unless its elements have to be destroyed, as in a vector of strings;
  - `push_back` and `push_front` of such a vector or string, from C++11 on. Before that, a vector that grows copies all
    that is in it.

  Any other copy is left out and listed. Examples are assigning a map, set, list or deque, `emplace_back`, adding a
  container to a map or set, elements of a class of your own, a class that has a container as a member, a map or set that
  is not ordered by numbers or pointers, and a container with a hash, of which the table can be much larger than what is
  in it. So is a copy of the element that a loop is at, because the loop can swap each in turn with a large one, and one
  in the default value of a member or parameter, which can have the same names for other variables. A copy that the
  compiler leaves out, and a move, cost nothing. Destroying a container is listed too, unless that is constant.
- Only the function that makes a copy counts it. In every function that calls it, directly or not, the copy is left out
  and listed, because the function can change an argument before it copies it. An argument that is passed by value is
  copied by the caller. In a recursion, all copies are listed.
- An algorithm can copy the function object that it is given any number of times. Unless that is trivial or impossible,
  `(copies of a function object)` is listed.
- The size of a container that is copied has its name, also if the function makes it larger before.
- Finding, adding or removing one key in an unordered container of the standard library (`std::unordered_map` and the
  like) counts as constant. **That is the average, not the worst case**: see [below](#lookups-in-maps-and-sets).
- Destroying a parameter that is passed by value belongs to the caller, and is not in the cost of the function itself.
- The start of a loop is taken as not negative, unless the function shows that it can be.
- The size of a loop is what it is at the start. If the loop itself visibly makes it larger, the loop is `iter@N`. So is
  a loop to an end that is kept in a variable (`it != end`), if it does more with the container than reading it, unless
  adding elements would make that end invalid, as for a vector. Calling a member function that can change a container of
  the standard library counts as making it larger, unless it is known never to do that. So `m[key]` counts, also if the
  key is there already. The same goes for giving the container to a function of the standard library that could change it
  itself, except for printing, formatting and what is in `std::ranges` other than `std::ranges::swap`. One that only
  passes it on, such as `std::make_unique` or `std::ref`, is like any other function that the loop calls, see below.
  Swapping two rows of the same matrix does not count, because a name such as `rows[...]` stands for the largest row.

And these are known gaps, which do not show in the result:

- An overrider in another source file is not seen if there is one in this file.
- A loop does not notice that a function that it calls makes a container, a bound or a row larger, or that this happens
  through another name for it, such as a pointer, or `rows[b]` for `rows[a]` if `a` and `b` are the same. It also does not notice if the step becomes zero (`i += step`, or
  `i += block.size()` after reading an empty block).
- A loop to an end that is kept in a variable does not notice that a constant or static member function, a lambda, or a
  function that gets a pointer to the container adds elements to it, as `tool.add(list)` can.
- In a template that is not instantiated, a loop may not notice that its body changes the counter, such as through a call,
  and a start in braces (`for (T i{-first}; ...)`) is taken as zero.
- Names leave out casts and `this->`, so two objects can get the same name, in loops and in copies. Examples are a
  member of a base class and one of the derived class (`static_cast<Base const &>(d).name` becomes `d.name`), and a member
  and a parameter (`this->row` becomes `row`).
- Code that the compiler rejected can be missing altogether.
- The cost of an own `get` for structured bindings, of catching an exception by value, of functions that a `cleanup`
  attribute names, and of constructing an array with a variable length (a compiler extension) is not counted.

The `XFAIL` lines in `tests/cases` have more, with the right answers.

### Lookups in maps and sets

For the associative containers of the standard library, a lookup by key costs `log(count(m))` if they are ordered, also in
the worst case, and a constant on average if not. So does adding or removing one element. `count(m)` is the size when
the call runs: if a loop fills the container, it is the size that it gets.

- **Equal elements.** Counting or removing a key in a `multi` container goes through all elements with that key, and so
  does `count` with a key of another type. How many those are is printed as `count(m.equal_range(...))`, after the function
  that finds them, also if the code does not call it. In an unordered one, that also goes for removing by iterator.
- **What a key costs.** The tool follows what the code of the standard library runs for the types in question: the
  comparator, hash and equality, and the operators that those use. What it finds is part of the cost, once per step for a
  tree: `log(count(m))` for keys that are numbers, and `log(count(m))*unknown(ex::operator<)` if your own operator depends
  on a size. This follows the version of C++ and of the standard library that you analyze with. If the library itself does
  something that is not known to be constant, such as comparing the characters of a `std::string`, the result is
  incomplete, and names the function under `not counted`.
- **The element itself** is treated in the same way: a copy constructor, destructor or allocator of your own that runs is
  part of the cost, and copying or destroying a container that is in an element is `not counted`. Removing by key counts
  the destructor once per step of the search, which can be too high.
- **On average** means that the hash spreads the keys well, and that `max_load_factor` is not raised with the number of
  keys. The worst case is linear in the size of the container.
- **Removing the element that an iterator is at** is constant, amortized.
- **Behind a pointer or iterator,** the container is named as in a loop over it: `count(*p)` for `p->find(key)`.
- **Several elements at once** are not worked out, and also under `not counted`: inserting a range or a list, erasing a
  range, `clear`, `merge`, assigning, and `equal_range` of an ordered container with a key of another type. So are
  `extract` and inserting a node. What copying a whole container costs is described [above](#what-is-not-known).

This is only used if it is known that the call is to one of these containers. In a template that is not instantiated, for
example, `m.count(key)` counts as an algorithm that goes through all elements.

### Partitions (sparse structures)

Nested loops over a sparse representation are linear, not quadratic: summed over the rows, every element is visited
once. The analysis decodes this from the code:

- a loop over a part that is stored in another element for every iteration of an enclosing loop (`for (k = indptr[g]; k <
  indptr[g + 1]; ++k)` inside a loop over `g`, or `for (x : group)` inside `for (group : groups)`) walks a partition, and
  costs `total(...)` over the enclosing loop instead of a product;
- a second loop over the same partition inside the first costs `max(...)` per part: `total(X)*max(X)` (nnz times the
  longest row), the usual sparse bound.

That is only so if both of these are proven:

- **The enclosing loop never comes back to a part.** It only counts up, or only down, with a step in every iteration, and
  the index is its counter, plus or minus constants and variables that stay the same. Or it goes through a container of
  the standard library, an array, or a class with the iterators of one, also with `views::zip` or `views::enumerate`
  and structured bindings. With more than two levels, the loops in between
  go from `row[i]` to `row[i + 1]`, or over a stored element: the first `a[i]` rows are the same ones for every `i`.
- **The part is stored, not computed, and stays as it is.** It is an element of a container or array, a member of one,
  what is between two of them, or what a function returns that does nothing else than select it. Everything that the loop
  does with the container is known to leave the sizes alone, such as reading it or writing the elements of a row.

A row can also be a range class of your own, such as `IndexRange{indptr[g], indptr[g + 1]}`. Its code has to show that it
goes from the one to the other: the constructor only stores its arguments, or passes them to a `std::ranges::iota_view`
that the class derives from, and `begin()` and `end()` only return them, as a pointer or in an iterator that holds one
number and adds one to it.

`total` is therefore also missing for some loops that do walk each part once: rows in pairs (`ends[2 * i]` to
`ends[2 * i + 1]`), rows that are looked up in a map (`rows.at(i)`) or a tuple (`std::get<1>(t)`), ends that are read
as `*(p + i)` or from a view that the loop makes itself (`auto const p = std::span(ptr)`), other views such as `chunk`,
other iterators of your own, such as one that computes each row, a function that does more than select an
element (such as an `assert`), and a container that the loop passes to something that could change it, which includes
calling a member function that is not `const` on the object that has it. The result is then higher, or `iter@N`.

The ends of the rows are taken to increase, `indptr[g] <= indptr[g + 1]`: with `0, 1, 0, 1, ...` the loop walks the same
row again and again, and the result is too low. The same goes for pointers, views or references in different elements
that lead to the same rows, and for a loop that changes the rows by another name (`auto &same = *m;`).

`total(a[...])` is then the sum of all parts: of the lengths of the rows from `a[i]` to `a[i + 1]`, but of the numbers in
`a` themselves for a loop from 0 to `a[i]`. If `a` has the ends of rows, that is much more.

Anything else is multiplied by the most that it can be. For the triangle `for (j = 0; j < i; ++j)` that is the bound of
the loop over `i`, so the result is quadratic. An element that is looked up through an indirection (`starts[cols[r]]`)
keeps its name, which stands for the largest one. Without a known limit, the loop is `iter@N`.

If a partition cannot be derived, hint the structure from the command line instead of editing the code:

```bash
csa-complexity --partitioned=row_indptr_ --partitioned=starts file.cpp -- <compiler flags>
```

Every loop whose bound or range text (as printed in the results, e.g. `starts[...]`) contains the substring is then
treated as walking a partition. See `tests/cases/partitioned`, `proven_partitions`, `index_ranges`, `triangular_loops`,
`hinted` and `unhinted`.

### Bounds in graph terms

The analysis expresses cost in the sizes it finds in the code, such as `total(row_indptr_[...])` (the number of
nonzeros of a CSR matrix). What those sizes are in terms of the problem, such as nodes in a graph, is a fact about the
input that the code does not show. State it as a hint, and the results are rewritten with it:

```bash
csa-complexity --bound 'total(row_indptr_[...])=nnz' --bound 'nnz=n_tree + n_cycle^2' file.cpp -- <compiler flags>
```

`--bound '<pattern>=<expression>'` replaces the symbol `<pattern>`, spelled as the results print it, by
`<expression>`, a polynomial in symbols and integers with `+`, `*`, `^` and parentheses. The pattern may also be a
product of symbols (`max(X)*total(X)`), which is replaced wherever it divides a term. Bounds apply in the order given,
so a later one can rewrite what an earlier one introduced. A bound is refused if it, or a part of it, has a degree above
32 or more than 256 terms. This limit is per bound: several bounds together, or a long one that the code raises to a
power, can still take very long, and several after each other can even give a result that is too low.

The analysis does not check a bound. A result is only as good as its hints, so keep them next to it.

#### Example: sparse LU on a power grid

`tests/cases/graph_bounds` is a sparse LU factorization. **Derived from the code** is
`O(max(row_indptr_[...])*total(row_indptr_[...]) + size_)`: the number of nonzeros times the longest row, plus the number of
rows.

The matrix has one row per node of the grid. The rest is **not in the code**, but knowledge about grids: if nodes with few
neighbours are eliminated first, the `n_tree` nodes in the radial part create no fill-in, and have `O(n_tree)` nonzeros and
work. Only the `n_cycle` nodes on cycles, and on the paths from the source to them, fill in: at most `n_cycle^2` nonzeros.
With the hints in that file, the result of `factorize` is `O(n_cycle^2 + n_tree)`.

- The hints replace the product `max(...)*total(...)` as a whole. The longest row is in the meshed part, so multiplying it
  by all nonzeros would give a term `n_tree*n_cycle` that no pivot costs.
- `n_cycle^2` for the work, unlike for the nonzeros, is an assumption about how much the meshed part fills in, not a bound.
  A sparse matrix alone does not rule out `n_cycle^3`: random 3-regular graphs, measured with a minimum degree ordering,
  are cubic. Hint `n_tree + n_cycle^3` for a worst case.

### Compiler flags

The tool parses the code with the compiler flags after `--`. Without `--`, it takes them from the
`compile_commands.json` or `compile_flags.txt` in the directory given with `-p`, or else in the directory of the source
file or one of its parents.

- **Flags from such a database are filtered.** It belongs to the analyzed code, and some flags make Clang run a program
  or overwrite a file. Only flags that affect parsing are passed on: include paths, macros, the language standard and
  dialect, sanitizers, the target and its features, the choice of standard library, and warnings. The tool ignores all
  others, and names those that could matter on stderr (not `-c`, `-o`, `-g` and the like). The list is in
  `src/complexity/flags.cppm`. The compiler that the database names is not used either, but the Clang that the tool was
  built with; if that finds the wrong standard library, name one with `--gcc-toolchain=` or `--sysroot=`.
- **`--trust-compile-flags` passes on all of them.** Only use it for code that you would also build. It is needed for
  code that imports C++20 modules, because the compiled modules (`-fmodule-file=`) are binary files that Clang trusts.
- **Flags after `--` are all passed on.** You typed them, like the command itself. Do not copy them from code that you
  do not trust. If they do not compile anything, such as `-E`, the tool stops with exit status 2. Flags given with
  `--extra-arg` are added to the database, and are filtered with it.

Files are read as C++, also headers named `.h` and files with an unknown extension. Read as C are only `.c` files, files
of which the flags say so with `-x c`, and headers that are not in the database and get the flags of a similar `.c`
file.

### Exit status and JSON output

The exit status is 0 if every source file was analyzed, also if it has compile errors; 1 if a file was not analyzed, for
example because it, or the directory of its compile command, does not exist (stderr names it, the other files are still
reported); and 2 for invalid options.

A function that does not compile, or is in a file that was not analyzed, is missing from the results. stderr names the
files with compile errors as well, and `"all_code_analyzed"` is then false in every entry of the JSON output, also in those
of other files. A file without any function left has no entry of its own that could say so.

For programs that read the JSON output, every entry also has:

- `"source"`: the name as in the source code, which is the same for all instances of a template;
- `"parameters"`: their types, which tell overloads apart;
- `"terms"`: the terms of `"big_o"`, each a list of factors with a `"symbol"`, its `"kind"`, whether it is the logarithm of
  that symbol (`"log"`), and the `"exponent"`. A constant is one term without factors. What is called after its line
  (`iter@5`, `lambda@7`), and a recursion, also has a `"place"`: its file, line and column. Two loops can have the same line
  number, for example in two files. `"big_o"` has them as one symbol, but here each is one of its own.

## Comparing two versions of the code

`src/compare/compare.py` takes the JSON output for two versions of a code base, and reports which functions got worse.
Analyze both with the same version of the tool and the same options. This example works from the root of the
repository:

```bash
csa=tmp/build/src/complexity/csa-complexity
$csa --json tests/compare/old/grid.cpp -- -std=c++23 > tmp/old.json
$csa --json tests/compare/new/grid.cpp -- -std=c++23 > tmp/new.json
uv run src/compare/compare.py tmp/old.json tmp/new.json --config tests/compare/grid.toml
```

```text
WORSE  3 functions compared, 1 worse, 1 with a new unknown cost (0 functions are new, 0 are gone)

RED     grid::solve  grid.cpp:24  linear -> quadratic
          new: count(loads)*count(voltage)

YELLOW  grid::report  grid.cpp:29
          new, not counted or unknown: std::vector::vector
```

The configuration names the functions to check, and what may appear in them without an alarm, with the reason. Without
`--config`, all functions are checked.

```toml
functions = ["grid::solve", "grid::report", "grid::upd*"] # without template arguments; `*` is any text

[harmless]
"std::format" = "only makes the text of errors"
```

- **Red:** the class goes up, or the degree: how many sizes are multiplied, including loops of an unknown size, and
  then how many logarithms.
- **Yellow:** a cost that is [not known or not counted](#what-is-not-known) is new. Or a call of unknown cost, a loop
  of unknown size or a recursion is multiplied by more sizes than before, for example because it moved into a loop. One
  more loop of unknown size, or one more lambda of unknown cost, is new as well. The sizes are compared for each
  loop, lambda and recursion, and for each name of a function.
- **Only listed:** other new terms, and all changes in functions that are not chosen.
- **Ignored:** moved lines, other names for sizes, constant factors, new and removed functions, and terms that are
  gone.

`(code of an unused defaulted function)` is new, and so yellow, if a source file no longer uses a function with `= default`,
or if another one includes its header without using it: "unused" is about one source file. If that is not worth an alarm, add
`"(code of an unused defaulted function)" = "<reason>"` under `[harmless]`. A change in what such a function costs does not
show either way.

The exit status is 0 if nothing is worse, 1 if something is, and 2 if the results cannot be compared, or not
completely: code that was not analyzed or does not compile, a result that cannot be read or is from another version of
the tool, less than half of the functions in both results, or a chosen name that no function has. Yellow
counts as worse, because an unknown cost can be anything, and a check that passes is not read. `--yellow-passes`
changes that. `--format` can also be `markdown` or `json`, and `--all` lists everything.

Overloads and template instances are compared one by one, and reported as one function. They are matched by their name
and the types of their parameters. Those that are left, for example because a type has another name, are matched by
cost, and if the numbers differ, new ones are compared with the most expensive old one. For a chosen function, a note
says so, and also if one is gone. The start of `compare.py` has the exact rule.

"Nothing worse" does not mean "not slower". These changes do not raise an alarm:

- more of a cost that was not counted before, such as resizing a second vector, also if it is in a loop;
- a lambda of unknown cost that is replaced by another one: a lambda has no name, and what it costs is not in the
  result. The same goes for a loop of unknown size, and for a call of a function without a readable name
  (`unknown(call@N)`);
- a call of a function of unknown cost that is repeated more often, if the same function is also called elsewhere with
  as many sizes. The new term is listed, unless an old one covers it;
- two unknown costs that are multiplied by each other instead of added: only the new term is listed;
- another size in the place of the old one, such as all rows instead of one row: this looks like another name;
- a new term of the same degree, also if its size is much larger in practice;
- an overload or instance that got worse while its name or the types of its parameters changed, if another one that is
  gone was as expensive. The same goes for instances for different lambdas, which only differ in line numbers;
- an expensive new function, unless a chosen function calls it.

An unknown function with another name is yellow, although it can be the same one. "Not there any more" in the report
helps to see that. Functions that call each other recursively can also give a yellow if only their order in the file
changes, because which `depth(f)` is left depends on the one that is analyzed first.
