// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Subtracting something that can be negative makes a bound larger. That is likely if it is all that is left (`0 -
// first` is the number of elements before zero), or if the code negates it.
//
// CHECK: ex::before_zero O(first)
// CHECK: ex::before_zero_negated O(first)
// CHECK: ex::before_zero_argument O(first)
// CHECK: ex::up_to_ten O(first)
// CHECK: ex::minus_negated O(m + n)
//
// controls: otherwise a difference is at most what is subtracted from
//
// CHECK: ex::difference O(n)
// CHECK: ex::minus_constant O(n)
// CHECK: ex::minus_minus_one O(n)
// CHECK: ex::constant_triangle O(1)

namespace ex {
void count_to(int n) {
    for (int i = 0; i < n; ++i) {
    }
}
void before_zero(int first) {
    for (int i = 0; i < 0 - first; ++i) {
    }
}
void before_zero_negated(int first) {
    for (int i = 0; i < -first; ++i) {
    }
}
void before_zero_argument(int first) { count_to(0 - first); }
void up_to_ten(int first) {
    for (int i = 0; i < 10 - first; ++i) {
    }
}
void minus_negated(int n, int m) {
    for (int i = 0; i < n - (-m); ++i) {
    }
}
void difference(int n, int m) {
    for (int i = 0; i < n - m; ++i) {
    }
}
void minus_constant(int n) {
    for (int i = 0; i < n - 1; ++i) {
    }
}
void minus_minus_one(int n) {
    for (int i = 0; i < n - (-1); ++i) {
    }
}
void constant_triangle() {
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 8 - i; ++j) {
        }
    }
}
} // namespace ex
