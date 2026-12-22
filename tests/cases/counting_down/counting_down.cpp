// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Known gap: a loop that counts down runs as often as the same loop counting up. The number of iterations comes from
// where it starts, not from the constant it is compared with. The back substitution is the second loop of `solve` in
// graph_bounds, on its own: there, the first loop adds the same terms and hides the gap.
//
// XFAIL: ex::reverse O(n)
// XFAIL: ex::reverse_nested O(n^2)
// XFAIL: ex::back_substitution O(n + total(row_start[...]))
//
// control: counting up
// CHECK: ex::forward O(n)
// CHECK: ex::forward_substitution O(n + total(row_start[...]))

#include <span>

namespace ex {
void forward(std::span<int> values, int n) {
    for (int i = 0; i < n; ++i) {
        values[i] = 0;
    }
}

void reverse(std::span<int> values, int n) {
    for (int i = n - 1; i >= 0; --i) {
        values[i] = 0;
    }
}

void reverse_nested(std::span<int> values, int n) {
    for (int i = n - 1; i >= 0; --i) {
        for (int j = n - 1; j >= 0; --j) {
            values[i] += values[j];
        }
    }
}

void forward_substitution(std::span<double const> lu, std::span<int const> row_start, std::span<int const> columns,
                          std::span<double> x, int n) {
    for (int row = 0; row != n; ++row) {
        for (int k = row_start[row]; k < row_start[row + 1]; ++k) {
            x[row] -= lu[k] * x[columns[k]];
        }
    }
}

void back_substitution(std::span<double const> lu, std::span<int const> row_start, std::span<int const> columns,
                       std::span<double> x, int n) {
    for (int row = n - 1; row != -1; --row) {
        for (int k = row_start[row]; k < row_start[row + 1]; ++k) {
            x[row] -= lu[k] * x[columns[k]];
        }
    }
}
} // namespace ex
