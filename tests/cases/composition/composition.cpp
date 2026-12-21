// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Cost composition across calls: arguments are substituted into the callee's cost, also for calls that are dependent
// (inside templates).
// CHECK: ex::work O(n)
// CHECK: ex::with_literal O(1)
// CHECK: ex::with_size O(count(v))
// CHECK: ex::with_param O(m)
// CHECK: ex::indexed_bound O(indptr[...])
// CHECK: ex::sum_twice O(count(data))
// CHECK: ex::Outer::go O(count(s))
// CHECK: ex::dependent_free O(count(t))
// CHECK: ex::call_local_lambda O(count(a))

#include <span>
#include <vector>

namespace ex {
void work(int n) {
    for (int i = 0; i < n; ++i) {
    }
}

void with_literal() { work(3); }
void with_size(std::vector<int> const &v) { work(v.size()); }
void with_param(int m) { work(m); }

void indexed_bound(int const *indptr, int r) {
    for (int i = 0; i < indptr[r + 1]; ++i) {
    }
}

int sum(std::span<int const> values) {
    int s = 0;
    for (auto v : values)
        s += v;
    return s;
}
int sum_twice(std::span<int const> data) { return sum(data) + sum(data); }

template <typename T> struct Inner {
    void run(std::span<int const> values) {
        for (auto v : values) {
        }
    }
};
template <typename T> struct Outer {
    Inner<T> inner_;
    void go(std::span<int const> s) { inner_.run(s); }
};

template <typename T> int dependent_free(T t) { return sum(t); }
} // namespace ex

namespace ex {
// the closure object of a lambda is not one of its arguments
void call_local_lambda(std::vector<int> &a, std::vector<int> &b) {
    auto zero_first = [](std::vector<int> &x, std::vector<int> &) {
        for (int &e : x) {
            e = 0;
        }
    };
    zero_first(a, b);
}
} // namespace ex
