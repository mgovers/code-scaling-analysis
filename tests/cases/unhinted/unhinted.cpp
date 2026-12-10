// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Same code as the `hinted` test case, without the hint: the partition cannot be derived through the indirection, so
// the loops are (conservatively) a product.
//

// CHECK: ex::sum_selected_rows_unhinted O(n*starts[...])

namespace ex {
long sum_selected_rows_unhinted(int const *cols, int const *starts, int const *data, int n) {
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
