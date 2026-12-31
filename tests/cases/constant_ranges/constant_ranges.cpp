// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A range class of literal size (`IdxRange{3}`) is constant, and so is a triangle in it.
//
// CHECK: ex::three O(1)
// CHECK: ex::per_side O(count(v))
// CHECK: ex::triangle O(1)
//
// Gap: a partition bound read into a local first (`diag_idx = diag[row]`) is not a partition. In a sparse
// matrix that is stored by rows, `diag[row]` is the place of the diagonal element.
//
// the same loop as lower_direct
// XFAIL: ex::lower_through_local O(n + total(diag[...]))
//
// controls
// CHECK: ex::per_side_index O(count(v))
// CHECK: ex::lower_direct O(n + total(diag[...]))

#include <ranges>
#include <span>
#include <vector>

namespace ex {
struct IdxRange : std::ranges::iota_view<int, int> {
    constexpr IdxRange(int stop) : std::ranges::iota_view<int, int>{0, stop} {}
};

int three() {
    int sum = 0;
    for (int side : IdxRange{3}) {
        sum += side;
    }
    return sum;
}

int triangle() {
    int sum = 0;
    for (auto const row : IdxRange{3}) {
        for (auto const column : IdxRange{row}) {
            sum += column;
        }
    }
    return sum;
}

void per_side(std::vector<int> &v) {
    for (int side : IdxRange{3}) {
        for (int &e : v) {
            e += side;
        }
    }
}

void per_side_index(std::vector<int> &v) {
    for (int side = 0; side < 3; ++side) {
        for (int &e : v) {
            e += side;
        }
    }
}

void lower_direct(std::span<int const> indptr, std::span<int const> diag, std::span<double> lu, int n) {
    for (int row = 0; row < n; ++row) {
        for (int k = indptr[row]; k < diag[row]; ++k) {
            lu[k] = 0;
        }
    }
}

void lower_through_local(std::span<int const> indptr, std::span<int const> diag, std::span<double> lu, int n) {
    for (int row = 0; row < n; ++row) {
        int const diag_idx = diag[row];
        for (int k = indptr[row]; k < diag_idx; ++k) {
            lu[k] = 0;
        }
    }
}
} // namespace ex
