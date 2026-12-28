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
// CHECK: ex::number_parentheses O(first + high) complete
//
// If the type of the counter is known, the start is shown as `{...}`, as the contents of brackets are left out of a
// name. That stands for `-first` in all of these, also if it is found through an array, an object or a comma.
//
// CHECK: ex::number_braces O(high + {...}) complete
// CHECK: ex::number_equals_braces O(high + {...}) complete
// CHECK: ex::number_assigned O(high + {...}) complete
// CHECK: ex::number_element O(high + {...}) complete
// CHECK: ex::number_member O(high + {...}) complete
// CHECK: ex::number_comma O(high + {...}) complete
//
// What `T` makes of two values, or of any number of them, is not known. It can be `-first`.
//
// CHECK: ex::two_values O(iter@N) incomplete
// CHECK: ex::pack O(iter@N) incomplete
//
// `limit` is an object, and converting it to a number gives a negative one.
//
// CHECK: ex::converted O(iter@N) incomplete
// CHECK: ex::number_converted O(high + {...}) complete
//
// The counter starts at the bound, but it is one further at the first comparison: it goes through all values of `T`, or
// never gets back.
//
// CHECK: ex::at_the_bound O(iter@N) incomplete
// CHECK: ex::at_the_bound_equals O(iter@N) incomplete
// CHECK: ex::number_at_the_bound O(iter@N) incomplete
//
// The counter can be past the bound already: it has counted before the loop, or something is added to it for the
// comparison.
//
// CHECK: ex::moved_before O(iter@N + n) incomplete
// CHECK: ex::with_offset O(iter@N) incomplete
//
// These are five iterations. Whether the counter gets to the bound is only looked at for a start that is not in braces.
//
// XFAIL: ex::up_to_zero O(1) incomplete
//
// Controls: `{}` is zero, and a constant does not matter.
//
// CHECK: ex::empty O(high) incomplete
// CHECK: ex::constant O(high) incomplete
// CHECK: ex::number_empty O(high) complete
//
// A start at a number that is a parameter only makes the loop shorter, but it is not looked at in a list with a known
// type.
//
// XFAIL: ex::parameter O(high) incomplete
// XFAIL: ex::number_parameter O(high) complete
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
void number_element(int first, int high) {
    int starts[1] = {-first};
    for (int i{starts[0]}; i < high; ++i) {
    }
}
void number_comma(int first, int high) {
    for (int i{(void(), -first)}; i < high; ++i) {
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
struct Limit {
    int size;
    operator int() const { return -size; }
};
template <typename T> void converted(Limit limit, int high) {
    for (T i{limit}; i < high; ++i) {
    }
}
void number_converted(Limit limit, int high) {
    for (int i{limit}; i < high; ++i) {
    }
}
void number_member(int first, int high) {
    Limit limit{-first};
    for (int i{limit.size}; i < high; ++i) {
    }
}
template <typename T> void at_the_bound() {
    T i{0};
    do {
        ++i;
    } while (i != 0);
}
template <typename T> void at_the_bound_equals() {
    T i = 0;
    while (++i != 0) {
    }
}
void number_at_the_bound() {
    unsigned i = 0;
    do {
        ++i;
    } while (i != 0);
}
template <typename T> void moved_before(int n) {
    T i{-5};
    while (i < n) {
        ++i;
    }
    while (i != 0) {
        ++i;
    }
}
template <typename T> void with_offset() {
    for (T i{-1}; i + 2 != 0; ++i) {
    }
}
template <typename T> void up_to_zero() {
    for (T i{-5}; i != 0; ++i) {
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
