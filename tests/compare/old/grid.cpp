// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The old version of the example in the README. tests/compare/new has the new one.
#include <vector>

namespace grid {
template <class T> T total_load(std::vector<T> const &loads) {
    T total{};
    for (T const &load : loads)
        total += load;
    return total;
}

template <class F> void for_each_node(int n_node, F f) {
    for (int node = 0; node < n_node; ++node)
        f(node);
}

void solve(std::vector<double> &voltage, std::vector<double> const &loads) {
    double const total = total_load(loads);
    for (double &u : voltage)
        u -= total;
}

void report(std::vector<double> const &voltage, std::vector<double> &out) {
    for_each_node(3, [&](int node) { out[node] = voltage[node]; });
}

void update(std::vector<double> &voltage) {
    for (double &u : voltage)
        u = 1.0;
}
} // namespace grid
