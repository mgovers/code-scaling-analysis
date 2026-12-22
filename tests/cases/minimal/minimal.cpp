// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The smallest useful test case. Expectations are checked by tests/test_cases.cpp:
// CHECK: ex::constant O(1)
// CHECK: ex::linear O(count(values))

#include <span>

namespace ex {
int constant(int a, int b) { return a + b; }

int linear(std::span<int const> values) {
    int sum = 0;
    for (auto v : values) {
        sum += v;
    }
    return sum;
}
} // namespace ex
