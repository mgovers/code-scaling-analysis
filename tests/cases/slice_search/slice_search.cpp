// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Gap: a search in one row of a sparse matrix is charged for all of the column indices. An example is looking
// up the place of an element by its row and column.
//
// each row is searched once: all rows together are the column indices once
// XFAIL: ex::once_per_row O(n_rows + total(indptr[...]))
// every entry of a row is searched in that row: nnz times the longest row
// XFAIL: ex::once_per_entry O(max(indptr[...])*total(indptr[...]) + n_rows)
// XFAIL: ex::through_helper O(max(indptr[...])*total(indptr[...]) + n_rows)
//
// control: a search over the whole array is charged for the whole array
// CHECK: ex::whole_array O(count(col_indices)*n_rows)

#include <algorithm>
#include <vector>

namespace ex {
void once_per_row(std::vector<int> const &col_indices, std::vector<int> const &indptr, int n_rows) {
    for (int row = 0; row < n_rows; ++row) {
        auto const first = col_indices.begin() + indptr[row];
        auto const last = col_indices.begin() + indptr[row + 1];
        std::find(first, last, row);
    }
}

void once_per_entry(std::vector<int> const &col_indices, std::vector<int> const &indptr, int n_rows) {
    for (int row = 0; row < n_rows; ++row) {
        for (int entry = indptr[row]; entry < indptr[row + 1]; ++entry) {
            std::find(col_indices.begin() + indptr[row], col_indices.begin() + indptr[row + 1], col_indices[entry]);
        }
    }
}

int find_entry(std::vector<int> const &col_indices, int begin, int end, int col) {
    auto const first = col_indices.begin() + begin;
    auto const last = col_indices.begin() + end;
    return std::find(first, last, col) - col_indices.begin();
}

void through_helper(std::vector<int> const &col_indices, std::vector<int> const &indptr, int n_rows) {
    for (int row = 0; row < n_rows; ++row) {
        for (int entry = indptr[row]; entry < indptr[row + 1]; ++entry) {
            find_entry(col_indices, indptr[row], indptr[row + 1], col_indices[entry]);
        }
    }
}

void whole_array(std::vector<int> const &col_indices, int n_rows) {
    for (int row = 0; row < n_rows; ++row) {
        std::find(col_indices.begin(), col_indices.end(), row);
    }
}
} // namespace ex
