// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A hinted partition that is walked in a function of its own: the parts belong to the loop around the call. Any loop
// further out repeats all of it.
//
// OPTION: partitioned=starts
// CHECK: ex::sum_row O(total(starts[...]))
// CHECK: ex::sum_selected_rows O(n + total(starts[...]))
// CHECK: ex::sum_repeatedly O(T*n + T*total(starts[...]))

namespace ex {
long sum_row(int const *starts, int const *data, int c) {
    long sum = 0;
    for (int k = starts[c]; k < starts[c + 1]; ++k) {
        sum += data[k];
    }
    return sum;
}

long sum_selected_rows(int const *cols, int const *starts, int const *data, int n) {
    long sum = 0;
    for (int r = 0; r < n; ++r) {
        sum += sum_row(starts, data, cols[r]);
    }
    return sum;
}

long sum_repeatedly(int const *cols, int const *starts, int const *data, int n, int T) {
    long sum = 0;
    for (int t = 0; t < T; ++t) {
        sum += sum_selected_rows(cols, starts, data, n);
    }
    return sum;
}
} // namespace ex
