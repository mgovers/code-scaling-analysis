// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A sparse LU factorization in the shape of power-grid-model's SparseLUSolver::prefactorize, expressed in graph terms
// with bound hints. Derived from the code (without hints) are the usual sparse bounds:
//   factorize: O(max(row_indptr_[...])*total(row_indptr_[...]) + size_)          nnz times the longest row
//   solve:     O(size_ + total(diag_lu_[...]) + total(row_indptr_[...]))          linear in nnz
// The hints below are facts about the input graph that the code does not show, and that the analysis does not check
// (see "Bounds in graph terms" in the README): with minimum-degree ordering the radial (tree) part of the graph has no
// fill-in, so its rows are as long as the node degree, and only the meshed (cyclic) part fills in. They are applied in
// order: the product first (before its factor is renamed), then the names, then what `nnz` is in graph terms.
//
// OPTION: bound=max(row_indptr_[...])*total(row_indptr_[...])=n_tree + n_cycle^2
// OPTION: bound=total(row_indptr_[...])=nnz
// OPTION: bound=total(diag_lu_[...])=nnz
// OPTION: bound=size_=n_tree + n_cycle
// OPTION: bound=nnz=n_tree + n_cycle^2
// CHECK: ex::SparseLU::factorize O(n_cycle^2 + n_tree)
// the second loop of `solve` counts down, which has no size yet, see tests/cases/counting_down
// XFAIL: ex::SparseLU::solve O(n_cycle^2 + n_tree)
// CHECK: ex::SparseLU::size O(1)

#include <span>

namespace ex {

class SparseLU {
  public:
    // in-place LU factorization of a symmetric-structure CSR matrix with pre-allocated fill-ins
    void factorize(std::span<double> lu) const {
        for (int pivot = 0; pivot != size_; ++pivot) {
            int const pivot_idx = diag_lu_[pivot];
            // rows below the pivot (by symmetry: the columns right of it)
            for (int l_ref = pivot_idx + 1; l_ref < row_indptr_[pivot + 1]; ++l_ref) {
                int const l_idx = col_indices_[l_ref];
                lu[l_idx] /= lu[pivot_idx];
                // Schur complement update of that row: this is where fill-in is written
                for (int u_idx = pivot_idx + 1; u_idx < row_indptr_[pivot + 1]; ++u_idx) {
                    lu[col_indices_[u_idx]] -= lu[l_idx] * lu[u_idx];
                }
            }
        }
    }

    // forward and backward substitution
    void solve(std::span<double const> lu, std::span<double> x) const {
        for (int row = 0; row != size_; ++row) {
            for (int idx = row_indptr_[row]; idx < diag_lu_[row]; ++idx) {
                x[row] -= lu[idx] * x[col_indices_[idx]];
            }
        }
        for (int row = size_ - 1; row != -1; --row) {
            for (int idx = diag_lu_[row] + 1; idx < row_indptr_[row + 1]; ++idx) {
                x[row] -= lu[idx] * x[col_indices_[idx]];
            }
            x[row] /= lu[diag_lu_[row]];
        }
    }

    int size() const { return size_; }

  private:
    int size_;
    std::span<int const> row_indptr_;
    std::span<int const> col_indices_;
    std::span<int const> diag_lu_;
};

} // namespace ex
