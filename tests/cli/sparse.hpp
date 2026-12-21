// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A miniature of a power grid model kernel: a sparse (CSR) admittance matrix times a voltage vector.
#pragma once

namespace grid {

struct YBus {
    int n_bus;
    int const *row_indptr;
    int const *col_indices;
    double const *admittance;
};

inline void injected_current(YBus const &y_bus, double const *u, double *i) {
    for (int row = 0; row < y_bus.n_bus; ++row) {
        i[row] = 0.0;
        for (int k = y_bus.row_indptr[row]; k < y_bus.row_indptr[row + 1]; ++k) {
            i[row] += y_bus.admittance[k] * u[y_bus.col_indices[k]];
        }
    }
}

} // namespace grid
