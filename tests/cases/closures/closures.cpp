// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Closures that were made by the same function each have their own values. Both are of the same type, so it is not
// known which of them a call is about: at most it costs what all of them do together.
//
// CHECK: ex::constant_and_big O(big)
// CHECK: ex::big_and_constant O(big)
// CHECK: ex::two_sizes O(a + b)
// CHECK: ex::two_containers O(count(v)*n + count(w)*n)
// CHECK: ex::two_named O(count(v)*n + count(w)*n)
//
// (a + b) * log(a + b), in which the logarithm of the sum is at most the sum of the logarithms
//
// CHECK: ex::sorts O(count(a)*log(count(a)) + count(a)*log(count(b)) + count(b)*log(count(a)) + count(b)*log(count(b)))
//
// controls: twice the same one, and one at a time
//
// CHECK: ex::same_twice O(big)
// CHECK: ex::one_by_one O(a + b)

#include <algorithm>
#include <vector>

namespace ex {
auto make(int k) {
    return [k] {
        for (int i = 0; i < k; ++i) {
        }
    };
}
auto make_scan(std::vector<int> const &values) {
    return [&values](int n) {
        int result = 0;
        for (int i = 0; i < n; ++i) {
            for (int x : values) {
                result += x;
            }
        }
        return result;
    };
}
auto make_sort(std::vector<int> &values) {
    return [&values] { std::sort(values.begin(), values.end()); };
}
template <class A, class B> void both(A a, B b) {
    a();
    b();
}
template <class A, class B> int both_with(A a, B b, int n) { return a(n) + b(n); }

void constant_and_big(int big) { both(make(3), make(big)); }
void big_and_constant(int big) { both(make(big), make(3)); }
void two_sizes(int a, int b) { both(make(a), make(b)); }
int two_containers(std::vector<int> const &v, std::vector<int> const &w, int n) {
    return both_with(make_scan(v), make_scan(w), n);
}
int two_named(std::vector<int> const &v, std::vector<int> const &w, int n) {
    auto const first = make_scan(v);
    auto const second = make_scan(w);
    return both_with(first, second, n);
}
void sorts(std::vector<int> &a, std::vector<int> &b) { both(make_sort(a), make_sort(b)); }
void same_twice(int big) { both(make(big), make(big)); }
void one_by_one(int a, int b) {
    make(a)();
    make(b)();
}
} // namespace ex
