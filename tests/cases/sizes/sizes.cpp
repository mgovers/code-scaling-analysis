// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What a bound or range is about. Arithmetic in a bound is arithmetic in the result; constant offsets and factors do
// not change how it grows, and a difference is at most what is subtracted from.
//
// CHECK: ex::product O(m*n)
// CHECK: ex::product_of_sizes O(count(a)*count(b))
// CHECK: ex::sum O(m + n)
// CHECK: ex::half O(n)
// CHECK: ex::remaining O(n^2)
// CHECK: ex::up_to_two_rows O(n + total(a[...]) + total(b[...]))
//
// a user's own functions called `total` and `log` are not a total and a logarithm: they are repeated and multiplied
// like any other bound
// CHECK: ex::user_total O(m*total(...))
//
// a local container is named after itself, also through its iterators, and two of them are two sizes
// CHECK: ex::sort_locals O(count(a) + count(left)*log(count(left)) + count(right)*log(count(right)))
// CHECK: ex::local_iterators O(count(a))

#include <algorithm>
#include <vector>

namespace ex {
void product(int n, int m) {
    for (int i = 0; i < n * m; ++i) {
    }
}

void product_of_sizes(std::vector<int> const &a, std::vector<int> const &b) {
    for (std::size_t i = 0; i < a.size() * b.size(); ++i) {
    }
}

void sum(int n, int m) {
    for (int i = 0; i < n + m + 1; ++i) {
    }
}

void half(int n) {
    for (int i = 0; i < n / 2; ++i) {
    }
}

void remaining(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n - i; ++j) {
        }
    }
}

void up_to_two_rows(int const *a, int const *b, int n) {
    for (int i = 0; i < n; ++i) {
        for (int k = 0; k < a[i] + b[i]; ++k) {
        }
    }
}

int total(int n) { return n; }
void user_total(int n, int m) {
    for (int i = 0; i < m; ++i) {
        for (int j = 0; j < total(n); ++j) {
        }
    }
}

void sort_locals(std::vector<int> const &a) {
    std::vector<int> left;
    std::vector<int> right;
    for (int x : a) {
        (x < 0 ? left : right).push_back(x);
    }
    std::sort(left.begin(), left.end());
    std::sort(right.begin(), right.end());
}

bool local_iterators(std::vector<int> const &a, int x) {
    auto const first = a.begin();
    auto const last = first + 10;
    return std::find(first, last, x) != last;
}
} // namespace ex
