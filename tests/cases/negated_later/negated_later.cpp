// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A variable can be used as it is first, and turn out to be negated by another one later. What was worked out for it
// before that does not hold for the negated one: for the caller, `lines` is at most target / 16, and `up`, which is
// (current - target) / 16, is at most current / 16. Only one of the two loops runs, but which one is not known, so both
// count.
//
// Sizes are worked out in the order of their names, so both orders are needed.
//
// CHECK: ex::scroll_to O(current + target)
// CHECK: ex::scroll_to_other_order O(current + target)
//
// control: without the negated one, a difference is at most what is subtracted from
//
// CHECK: ex::scroll_down_to O(target)

namespace ex {
void scroll_by(int pixels) {
    int const lines = pixels / 16;
    int const up = -lines;
    for (int i = 0; i < lines; ++i) {
    }
    for (int i = 0; i < up; ++i) {
    }
}
void scroll_to(int target, int current) { scroll_by(target - current); }

void scroll_by_other_order(int pixels) {
    int const n = pixels / 16;
    int const back = -n;
    for (int i = 0; i < n; ++i) {
    }
    for (int i = 0; i < back; ++i) {
    }
}
void scroll_to_other_order(int target, int current) { scroll_by_other_order(target - current); }

void scroll_down_by(int pixels) {
    int const lines = pixels / 16;
    for (int i = 0; i < lines; ++i) {
    }
}
void scroll_down_to(int target, int current) { scroll_down_by(target - current); }
} // namespace ex
