// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

#include "sparse.hpp"

void iterate(grid::YBus const &y_bus, double const *u, double *i, int max_iterations) {
    for (int iteration = 0; iteration < max_iterations; ++iteration) {
        grid::injected_current(y_bus, u, i);
    }
}
