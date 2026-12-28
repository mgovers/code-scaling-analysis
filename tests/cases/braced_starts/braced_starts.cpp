// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Known gap: in a template that is not instantiated, a start in braces is taken for zero.
//
// From `-first` up to `high` takes `high + first` steps, however the start is written: in the declaration of the
// counter, or in an assignment to it.
//
// XFAIL: ex::braces O(first + high) incomplete
// XFAIL: ex::assigned O(first + high) incomplete
//
// What `T` makes of two values is not known, and it can be negative: how often the loop runs is not known, as with
// `T i(-first, first)`.
//
// XFAIL: ex::two_values O(iter@N) incomplete
//
// Control: the same start in parentheses.
//
// CHECK: ex::parentheses O(first + high) incomplete

namespace ex {
template <typename T> void braces(T first, int high) {
    for (T i{-first}; i < high; ++i) {
    }
}
template <typename T> void assigned(T first, int high) {
    T i;
    for (i = {-first}; i < high; ++i) {
    }
}
template <typename T> void two_values(T first, int high) {
    for (T i{-first, first}; i < high; ++i) {
    }
}
template <typename T> void parentheses(T first, int high) {
    for (T i(-first); i < high; ++i) {
    }
}
} // namespace ex
