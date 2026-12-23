// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Where a loop starts counts, also if it is written in braces. In a template that is not instantiated, a list in braces
// has no type of its own: that is not a reason to take it for zero.
//
// From `-first` up to `high` takes `high + first` steps, however the start is written.
//
// CHECK: ex::braces O(first + high) incomplete
// CHECK: ex::equals_braces O(first + high) incomplete
// CHECK: ex::before_loop O(first + high) incomplete
// CHECK: ex::assigned O(first + high) incomplete
// CHECK: ex::parentheses O(first + high) incomplete
// CHECK: ex::equals O(first + high) incomplete
// CHECK: ex::number_braces O(first + high) complete
// CHECK: ex::number_equals_braces O(first + high) complete
// CHECK: ex::number_assigned O(first + high) complete
// CHECK: ex::number_parentheses O(first + high) complete
//
// What `T` makes of two values, or of any number of them, is not known. It can be `-first`.
//
// CHECK: ex::two_values O(iter@N) incomplete
// CHECK: ex::pack O(iter@N) incomplete
//
// Controls: `{}` is zero, a constant does not matter, and a start at a number that is a parameter only makes the loop
// shorter.
//
// CHECK: ex::empty O(high) incomplete
// CHECK: ex::constant O(high) incomplete
// CHECK: ex::parameter O(high) incomplete
// CHECK: ex::number_empty O(high) complete
// CHECK: ex::number_parameter O(high) complete
//
// The same for a counter of type `T`, but making a `T` from `first` may change that, as far as is known: then it can be
// negative. That is so for `T i = first` as well.
//
// XFAIL: ex::dependent_parameter O(high) incomplete
// XFAIL: ex::dependent_parameter_equals O(high) incomplete
//
// Control: all elements from the second one on, with a call of `end` for each. What `begin` and `end` do is not known.
//
// CHECK: ex::iterator O(count(items)*unknown(end) + unknown(begin)) incomplete

namespace ex {
template <typename T> void braces(T first, int high) {
    for (T i{-first}; i < high; ++i) {
    }
}
template <typename T> void equals_braces(T first, int high) {
    for (T i = {-first}; i < high; ++i) {
    }
}
template <typename T> void before_loop(T first, int high) {
    T i{-first};
    while (i < high) {
        ++i;
    }
}
template <typename T> void assigned(T first, int high) {
    T i;
    for (i = {-first}; i < high; ++i) {
    }
}
template <typename T> void parentheses(T first, int high) {
    for (T i(-first); i < high; ++i) {
    }
}
template <typename T> void equals(T first, int high) {
    for (T i = -first; i < high; ++i) {
    }
}
void number_braces(int first, int high) {
    for (int i{-first}; i < high; ++i) {
    }
}
void number_equals_braces(int first, int high) {
    for (int i = {-first}; i < high; ++i) {
    }
}
void number_assigned(int first, int high) {
    int i;
    for (i = {-first}; i < high; ++i) {
    }
}
void number_parentheses(int first, int high) {
    for (int i(-first); i < high; ++i) {
    }
}
template <typename T> void two_values(T first, int high) {
    for (T i{-first, first}; i < high; ++i) {
    }
}
template <typename T, typename... Values> void pack(int high, Values... values) {
    for (T i{values...}; i < high; ++i) {
    }
}
template <typename T> void empty(int high) {
    for (T i{}; i < high; ++i) {
    }
}
template <typename T> void constant(int high) {
    for (T i{-5}; i < high; ++i) {
    }
}
template <typename T> void parameter(int first, T high) {
    for (int i{first}; i < high; ++i) {
    }
}
template <typename T> void dependent_parameter(T first, int high) {
    for (T i{first}; i < high; ++i) {
    }
}
template <typename T> void dependent_parameter_equals(T first, int high) {
    for (T i = first; i < high; ++i) {
    }
}
void number_empty(int high) {
    for (int i{}; i < high; ++i) {
    }
}
void number_parameter(int first, int high) {
    for (int i{first}; i < high; ++i) {
    }
}
template <typename T> void iterator(T const &items) {
    for (auto it{items.begin() + 1}; it != items.end(); ++it) {
    }
}
} // namespace ex
