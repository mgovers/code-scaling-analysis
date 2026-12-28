// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Constant bounds whose product does not fit in 64 bits do not hide the loop inside them. 2^32 * 2^32 wraps to 0.
//
// CHECK: ex::beyond_the_limit O(n) complete
// CHECK: ex::ordinary O(n) complete

namespace ex {
void beyond_the_limit(int n) {
    for (long a = 0; a < 4294967296; ++a)
        for (long b = 0; b < 4294967296; ++b)
            for (int i = 0; i < n; ++i) {
            }
}

void ordinary(int n) {
    for (long a = 0; a < 4; ++a)
        for (long b = 0; b < 4; ++b)
            for (int i = 0; i < n; ++i) {
            }
}
} // namespace ex
