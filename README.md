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

Building needs an LLVM/Clang installation with development files:

```bash
uv run cmake -S . -B tmp/build -G Ninja -DLLVM_DIR=$(llvm-config --cmakedir) -DClang_DIR=$(llvm-config --libdir)/cmake/clang
uv run cmake --build tmp/build --target analyze_cases
# or directly, with `--path-filter` to include functions from headers:
tmp/build/src/complexity/csa-complexity --json file.cpp -- -std=c++23 -Iinclude
```

### Partitions (sparse structures)

Nested loops over a sparse representation are linear, not quadratic: summed over the rows, every element is visited once.
The analysis decodes this from the code:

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

## Tests

Test cases live in `tests/cases/<name>/<name>.cpp`. Each carries `// CHECK: <function> O(...)` expectations that are
verified by `ctest` (`tests/test_cases.cpp`, doctest); cases may deliberately not compile. `tests/test_polynomial.cpp` unit tests
the polynomial module.

```bash
uv run ctest --test-dir tmp/build --output-on-failure
```
