<!-- SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>

SPDX-License-Identifier: MPL-2.0 -->

# code-scaling-analysis
A tool to analyze the scaling of compiled code sections

## Complexity analysis (prototype)

`csa-complexity` (`tools/complexity`) is a Clang LibTooling tool that estimates the pre-optimization complexity of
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
uv run cmake --build tmp/build --target analyze_examples
# or directly, with `--path-filter` to include functions from headers:
tmp/build/tools/complexity/csa-complexity --json file.cpp -- -std=c++23 -Iinclude
```
