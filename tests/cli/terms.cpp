// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Input for the command line test: formulas with several terms, an exponent and a logarithm.
#include <algorithm>
#include <vector>

void work();

int products(int m, int n) {
    int sum = 0;
    for (int i = 0; i < m; ++i)
        for (int j = 0; j < n; ++j)
            for (int k = 0; k < n; ++k)
                sum += k;
    work();
    return sum;
}

void sorts(std::vector<int> &v) { std::sort(v.begin(), v.end()); }

int constant() { return 1; }
