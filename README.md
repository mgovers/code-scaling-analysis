<!-- SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>

SPDX-License-Identifier: MPL-2.0 -->

# code-scaling-analysis
A tool to analyze the scaling of compiled code sections

## Complexity analysis (prototype)

`csa-complexity` (`src/complexity`) is a Clang LibTooling tool that estimates the pre-optimization complexity of
functions from the AST, as a symbolic polynomial in loop/range sizes. Input that does not fully compile is analyzed as
far as Clang's error recovery allows.

Set up the development environment (CMake, Ninja, clang-format, gersemi, reuse, pre-commit) with
[uv](https://docs.astral.sh/uv/), and install the git hooks:

```bash
uv sync
uv run pre-commit install
```

Building needs an LLVM/Clang installation with development files, with its `clang++` on the `PATH`. The preset builds
with that, also when the default compiler of the system is another one, such as GCC:

```bash
uv run cmake --preset default
uv run cmake --build --preset default --target analyze_cases
# or directly, with `--path-filter` to include functions from headers:
tmp/build/src/complexity/csa-complexity --json file.cpp -- -std=c++23 -Iinclude
```

If CMake finds the wrong LLVM, add `-DLLVM_DIR=$(llvm-config --cmakedir) -DClang_DIR=$(llvm-config
--libdir)/cmake/clang`. See [CONTRIBUTING.md](CONTRIBUTING.md) for how to change the tool, and
[SECURITY.md](SECURITY.md) for which input it trusts.

### Reading the results

Symbols are printed from the code: `count(X)` is the length of a range `X`, `total(X)` and `max(X)` the sum and maximum
of the parts of a [partition](#partitions-sparse-structures), `iter@N` the unknown iteration count of the loop on line `N`, `log(...)` a
logarithm. `unknown(f)` is what a call of `f` costs, see [below](#what-is-not-known).

`depth(f)` is how deep the recursion of `f` goes, which the analysis does not derive; `(recursive)` after the class
(`"recursive": true` in JSON) marks the recursive function itself, and not always its callers. Take these results as a
lower bound: the cost of one call is added to `depth(f)`, not multiplied by it, and a function that calls itself more
than once per level, which can be exponential in its depth, gets the same `depth(f)`.

Symbols are shortened so generic code stays readable: contents of brackets become `...`, casts are dropped
(`static_cast<int>(n)` is `n`), a CRTP downcast of `this` (`*static_cast<Derived const *>(this)`) is named after the
type, template arguments and library namespaces (`boost::`, `detail::`, `iterators::`) are left out, and Boost Graph
Library iterator types are named after what they iterate (`csr_out_edge_iterator<...>` is `out_edges`). See
`tests/cases/normalized`.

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
  down, multiply or divide their variable, follow a list, or repeat a search have no size yet.
- **Library functions that are left out.** The bodies of functions in system headers, such as the standard library, are
  not analyzed. Some algorithms are modelled, and a list in `src/complexity/library.cppm` has the functions that are
  known to be constant. Any other one, such as copying a vector, is left out of the cost, and listed separately. So are
  operations that depend on the parameters of a template that is not instantiated, and expressions with compile errors.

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
- Destroying a parameter that is passed by value belongs to the caller, and is not in the cost of the function itself.
- The start of a loop is taken as not negative, unless the function shows that it can be.
- The size of a loop is what it is at the start. If the loop itself visibly makes it larger, the loop is `iter@N`. So is
  a loop to an end that is kept in a variable (`it != end`), if it does more with the container than reading it, unless
  adding elements would make that end invalid, as for a vector.

And these are known gaps, which do not show in the result:

- An overrider in another source file is not seen if there is one in this file.
- A loop does not notice that a function that it calls makes a container or a bound larger, or changes the step to zero
  (`i += step`, or `i += block.size()` after reading an empty block).
- Code that the compiler rejected can be missing altogether.
- The cost of an own `get` for structured bindings, of catching an exception by value, of functions that a `cleanup`
  attribute names, and of constructing an array with a variable length (a compiler extension) is not counted.

The `XFAIL` lines in `tests/cases` have more, with the right answers.

### Partitions (sparse structures)

Nested loops over a sparse representation are linear, not quadratic: summed over the rows, every element is visited
once. The analysis decodes this from the code:

- a loop whose bound or range uses an enclosing loop variable (`for (k = indptr[g]; k < indptr[g + 1]; ++k)` inside a
  loop over `g`, or `for (x : group)` inside `for (group : groups)`) walks a partition, and costs `total(...)` over the
  enclosing loop instead of a product;
- a second loop over the same partition inside the first costs `max(...)` per part: `total(X)*max(X)` (nnz times the
  longest row), the usual sparse bound.

When the partition cannot be derived, e.g. because the row is looked up through an indirection (`starts[cols[r]]`), the
analysis stays conservative and multiplies. Hint the structure from the command line instead of editing the code:

```bash
csa-complexity --partitioned=row_indptr_ --partitioned=starts file.cpp -- <compiler flags>
```

Every loop whose bound or range text (as printed in the results, e.g. `starts[...]`) contains the substring is then
treated as walking a partition. See `tests/cases/partitioned`, `hinted` and `unhinted`.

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
so a later one can rewrite what an earlier one introduced. In a test case, `// OPTION: bound=<pattern>=<expression>`
does the same.

A bound is an assumption that you supply. The analysis does not check it: it only does the arithmetic. A result that
contains a hinted symbol is only as good as the hint, so keep the hints next to the results they produced.

#### Example: sparse LU on a power grid

`tests/cases/graph_bounds` is a sparse LU factorization shaped like power-grid-model's
`SparseLUSolver::prefactorize`. This part is **derived from the code**: for every pivot row, the factorization updates
every pair of entries in the row. That gives `O(max(row_indptr_[...])*total(row_indptr_[...]))`, the number of nonzeros
times the longest row. The solve is linear in the nonzeros.

The matrix is the admittance matrix of the grid. There is one row per node, and a node's row has an entry for each of
its neighbours plus fill-in. The following is **not in the code**. It is domain knowledge about grids and the node
ordering:

- *Radial (tree) part.* Minimum-degree ordering eliminates the tree nodes first, from the leaves inward. Removing a
  leaf creates no fill-in, so a tree node's row keeps its original length, its degree + 1. With bounded node degree,
  the tree part has `O(n_tree)` nonzeros and `O(n_tree)` factorization work.
- *Meshed (cyclic) part.* Only the cycles create fill-in. A row of the cyclic block has at most `n_cycle` entries, so
  that part has at most `n_cycle^2` nonzeros.

So `nnz = O(n_tree + n_cycle^2)`. The derived product `max(row) * nnz` would be needlessly pessimistic here: the
longest row comes from the cyclic block, and multiplying it by the tree nonzeros gives an `n_tree*n_cycle` term that no
pivot actually costs. The hint therefore replaces the product as a whole, with the per-part cost:

```text
// OPTION: bound=max(row_indptr_[...])*total(row_indptr_[...])=n_tree + n_cycle^2
// OPTION: bound=total(row_indptr_[...])=nnz
// OPTION: bound=total(diag_lu_[...])=nnz
// OPTION: bound=size_=n_tree + n_cycle
// OPTION: bound=nnz=n_tree + n_cycle^2
// CHECK: ex::SparseLU::factorize O(n_cycle^2 + n_tree)
```

The `n_cycle^2` in the factorization bound is an assumption about how much the meshed part fills in, not a bound.
Factorization costs `n` plus the sum over the pivots of (blocks right of the pivot)^2. Here `n_cycle` counts the nodes
on cycles and on the paths from the source to them. Measured with power-grid-model's own ordering on synthetic graphs:

- radial grids, rings, ladders and a feeder with a fixed-size mesh are linear;
- growing 2D meshes are about `n^1.7`, sparse planar graphs about `n^1.6`;
- random 3-regular and complete graphs, which need long-range connections everywhere, are cubic.

So a sparse matrix alone does not rule out `n_cycle^3`; hint `n_tree + n_cycle^3` for a worst case. Either way, the
result is linear in the radial part. That follows from the tree argument above, not from the tool.

On power-grid-model itself, the same kind of hints rename the solver's symbols, for example
`--bound 'total(row_indptr_[...])=nnz' --bound 'size_=n_tree + n_cycle'`. Spell each pattern as that run prints it.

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

- more of a cost that was not counted before, such as a second copy of a vector, also if it is in a loop;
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

## Tests

Test cases live in `tests/cases/<name>/<name>.cpp`. Each carries `// CHECK: <function> O(...)` expectations that are
verified by `ctest` (`tests/test_cases.cpp`, doctest); cases may deliberately not compile. `tests/test_polynomial.cpp`
unit tests the polynomial module.

A known gap is written down as `// XFAIL: <function> O(...)`: the correct answer, which the analysis does not give yet.
The test fails as soon as it does, so that the fix turns the line into a `CHECK`. `absent` instead of `O(...)` expects
that the function is not reported; in every other case a function that is not reported is a failure. An expectation must
hold for every overload and template instantiation of the function; when instantiations differ, name one as the results
do (`f<int>`). `complete` or `incomplete` after `O(...)` expects that the result is marked as such. `CHECK:` or `XFAIL:`
anywhere else in the files of a case is an error, so that no expectation is skipped silently. A new directory in
`tests/cases` is picked up by itself. A case that needs several source files names the others with `// OPTION:
source=<file>`.

```bash
uv run ctest --preset default
```
