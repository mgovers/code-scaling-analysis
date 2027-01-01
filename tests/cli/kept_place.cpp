// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Input for the command line test: a name that an expectation in tests/cases cannot have.
#include <vector>

// The number at `f` is -n, so this runs n + 10 times: what is written through `v` counts, also if `f`, which is from
// the first call, is not proven to lead there.
int from_kept_place(std::vector<int> &v, int n) {
    static int *const f = v.data();
    v[0] = -n;
    int s = 0;
    for (int i = *f; i < 10; ++i) {
        ++s;
    }
    return s;
}
