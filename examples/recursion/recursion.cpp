// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// CHECK: (anonymous namespace)::factorial O(depth(factorial))
// CHECK: (anonymous namespace)::twice O(1)
// CHECK: (anonymous namespace)::use_template O(1)
//
namespace {
// recursion cannot be resolved to a closed form from the AST: it is reported as depth(<function>) * body
int factorial(int n) { return n <= 1 ? 1 : n * factorial(n - 1); }

template <typename T> T twice(T v) { return v + v; }

int use_template() { return twice(2) + twice(3); }
} // namespace
