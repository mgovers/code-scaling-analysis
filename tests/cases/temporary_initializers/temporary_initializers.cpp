// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// `T low(x)` is the same as `T low = x` in a template that is not instantiated, also if `x` makes temporary objects,
// such as the `-a` and `0` that `std::min(-a, 0)` refers to. All of these are incomplete, like everything that depends
// on template parameters.
//
// They take n + max(a, 0) steps: the first one is at `-a` if that is negative.
// CHECK: ex::from_negative O(a + n) incomplete
// CHECK: ex::by_negative O(a + n) incomplete
//
// The smallest element can be anything, also something negative, and finding it takes a step per element.
// CHECK: ex::by_smallest O(count(v) + low + n) incomplete
//
// `up` goes from 1 to n + 1, so that the second loop takes at most n steps, like the first one.
// CHECK: ex::by_counter O(n) incomplete
//
// A `T` that is made from m - 1 can be another number, so a caller only knows that it is what `end` is there.
// CHECK: ex::Caller::call O(Caller::count_to::end) incomplete
//
// It is not known what `T` makes of two values, so neither is how often this runs.
// CHECK: ex::from_two_values O(iter@N) incomplete
//
// Controls: the same with `=`.
// CHECK: ex::from_negative_assigned O(a + n) incomplete
// CHECK: ex::by_negative_assigned O(a + n) incomplete

#include <algorithm>
#include <vector>

namespace ex {
template <typename T> void from_negative(int n, int a) {
    for (T i(std::min(-a, 0)); i < n; ++i) {
    }
}
template <typename T> void from_negative_assigned(int n, int a) {
    for (T i = std::min(-a, 0); i < n; ++i) {
    }
}
template <typename T> void by_negative(int n, int a) {
    T low(std::min(-a, 0));
    for (int i = 0; i < n - low; ++i) {
    }
}
template <typename T> void by_negative_assigned(int n, int a) {
    T low = std::min(-a, 0);
    for (int i = 0; i < n - low; ++i) {
    }
}
template <typename T> void by_smallest(std::vector<int> const &v, int n) {
    T low(*std::min_element(v.begin(), v.end()));
    for (int i = 0; i < n - low; ++i) {
    }
}
template <typename T> void by_counter(int n) {
    T up(std::min(1, 2));
    for (int i = 0; i < n; ++i) {
        ++up;
    }
    for (int i = 0; i < n - up; ++i) {
    }
}
template <typename T> struct Caller {
    void count_to(int n) {
        T const end(n - std::max(0, 1));
        for (int i = 0; i < end; ++i) {
        }
    }
    void call(int m) { this->count_to(m); }
};
template <typename T> void from_two_values(int n, int a) {
    for (T i(std::min(-a, 0), 1); i < n; ++i) {
    }
}
} // namespace ex
