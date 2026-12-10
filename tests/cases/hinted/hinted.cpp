// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The row is looked up through an indirection (`cols[r]`), so the partition cannot be derived from the code. With the
// hint that `starts` partitions the data, the loops are linear in the total (the unhinted analysis is in the
// `unhinted` test case).
//
// OPTION: partitioned=starts
// CHECK: ex::sum_selected_rows O(n + total(starts[...]))

namespace ex {
long sum_selected_rows(int const *cols, int const *starts, int const *data, int n) {
    long total = 0;
    for (int r = 0; r < n; ++r) {
        int const c = cols[r];
        for (int k = starts[c]; k < starts[c + 1]; ++k) {
            total += data[k];
        }
    }
    return total;
}
} // namespace ex
