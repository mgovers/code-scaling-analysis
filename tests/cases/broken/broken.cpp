// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Input that does not compile: the analysis must still report what it can.
// CHECK: ex::ok_linear O(count(values)) complete
// a function that does not exist is as unknown as one without a body; an unknown operand is not a call
// CHECK: ex::adds_missing O(count(values)) incomplete
// CHECK: ex::calls_missing O(count(values) + unknown(this_does_not_exist)) incomplete

#include <span>

namespace ex {
int ok_linear(std::span<int const> values) {
    int s = 0;
    for (auto v : values)
        s += v;
    return s;
}

int adds_missing(std::span<int const> values) {
    int s = 0;
    for (auto v : values)
        s += undeclared_symbol + v;
    return s;
}

int calls_missing(std::span<int const> values) {
    int s = this_does_not_exist(values);
    for (auto v : values)
        s += undeclared_symbol + v;
    return s;
}
} // namespace ex
