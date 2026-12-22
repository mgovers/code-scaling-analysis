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
// Under a minus sign the sides of a difference swap: -(lo - hi) is hi - lo, which is at most hi.
//
// CHECK: ex::negated_difference O(hi)
// CHECK: ex::negated_difference_argument O(hi)
// CHECK: ex::zero_minus_difference O(hi)
// CHECK: ex::negated_cast O(hi)
// CHECK: ex::times_minus_one O(hi)
// CHECK: ex::divided_by_minus_two O(hi)
// CHECK: ex::fraction_of_negated O(hi)
// CHECK: ex::twice_negated O(lo)
// CHECK: ex::minus_difference O(hi + n)
// CHECK: ex::minus_from_zero O(m + n)
// CHECK: ex::minus_cast O(m + n)
// CHECK: ex::minus_multiple O(m + n)
// CHECK: ex::minus_scaled_difference O(hi*k + n)
//
// (lo - hi) * -k is (hi - lo) * k, which is at most hi * k; which sign `k` has is not known, so lo * k is allowed for
//
// CHECK: ex::product_of_negated O(hi*k + k*lo)
// CHECK: ex::negated_minus_one O(m)
//
// controls: otherwise a difference is at most what is subtracted from
//
// CHECK: ex::difference O(n)
// CHECK: ex::minus_constant O(n)
// CHECK: ex::minus_minus_one O(n)
// CHECK: ex::minus_almost O(n)
// CHECK: ex::minus_sum O(n)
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
void negated_difference_argument(int lo, int hi) { count_to(-(lo - hi)); }
void negated_difference(int lo, int hi) {
    for (int i = 0; i < -(lo - hi); ++i) {
    }
}
void zero_minus_difference(int lo, int hi) {
    for (int i = 0; i < 0 - (lo - hi); ++i) {
    }
}
void negated_cast(long lo, long hi) {
    for (int i = 0; i < -static_cast<int>(lo - hi); ++i) {
    }
}
void times_minus_one(int lo, int hi) {
    for (int i = 0; i < (lo - hi) * -1; ++i) {
    }
}
void divided_by_minus_two(int lo, int hi) {
    for (int i = 0; i < (lo - hi) / -2; ++i) {
    }
}
void fraction_of_negated(int lo, int hi) {
    for (int i = 0; i < -0.5 * (lo - hi); ++i) {
    }
}
void twice_negated(int lo, int hi) {
    for (int i = 0; i < -(-(lo - hi)); ++i) {
    }
}
void minus_difference(int n, int lo, int hi) {
    for (int i = 0; i < n - (lo - hi); ++i) {
    }
}
void minus_from_zero(int n, int m) {
    for (int i = 0; i < n - (0 - m); ++i) {
    }
}
void minus_cast(int n, int m) {
    for (int i = 0; i < n - static_cast<int>(-m); ++i) {
    }
}
void minus_multiple(int n, int m) {
    for (int i = 0; i < n - -2 * m; ++i) {
    }
}
void minus_scaled_difference(int n, int lo, int hi, int k) {
    for (int i = 0; i < n - (lo - hi) * k; ++i) {
    }
}
void product_of_negated(int lo, int hi, int k) {
    for (int i = 0; i < (lo - hi) * -k; ++i) {
    }
}
void negated_minus_one(int m) {
    for (int i = 0; i < -(m - 1); ++i) {
    }
}
void minus_almost(int n, int m) {
    for (int i = 0; i < n - (m - 1); ++i) {
    }
}
void minus_sum(int n, int m, int k) {
    for (int i = 0; i < n - (m + k); ++i) {
    }
}
} // namespace ex
