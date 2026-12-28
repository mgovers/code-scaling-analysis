// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The new version of the example in the README. Compared with tests/compare/old:
//  - `solve` adds up the loads for every node: worse;
//  - `report` copies a vector from two iterators, which is not counted: a new unknown cost;
//  - `update` only has another name for its parameter, and everything is on another line: nothing.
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
    for (double &u : voltage)
        u -= total_load(loads);
}

void report(std::vector<double> const &voltage, std::vector<double> &out) {
    std::vector<double> const copy(voltage.begin(), voltage.end());
    for_each_node(3, [&](int node) { out[node] = copy[node]; });
}

void update(std::vector<double> &voltage_pu) {
    for (double &u : voltage_pu)
        u = 1.0;
}
} // namespace grid
