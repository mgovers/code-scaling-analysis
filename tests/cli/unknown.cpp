// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Input for the command line test: a function that is only declared, one whose cost is left out, and neither.
#include <vector>

namespace lib {
void solve(int);
}

void solve_all(int n) {
    for (int i = 0; i < n; ++i) {
        lib::solve(i);
    }
}

void copy(std::vector<int> const &values) { std::vector<int> result(values.begin(), values.end()); }

int sum(std::vector<int> const &values, int n) {
    int result = 0;
    for (int i = 0; i < n; ++i) {
        result += values[i];
    }
    return result;
}
