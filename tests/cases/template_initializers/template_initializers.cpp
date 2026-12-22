// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// `T low(x)` is the same as `T low = x`, also in a template that is not instantiated, where it is not known yet what
// the parentheses mean. With more values in them, it is not known what `low` is. All of these are incomplete, like
// everything that depends on template parameters.
//
// They take `high + first` steps, and the first one does not start at 0, but at `-first`.
// CHECK: ex::from_negative O(first + high) incomplete
// CHECK: ex::by_negative O(first + high) incomplete
//
// A constant does not matter.
// CHECK: ex::from_constant O(high) incomplete
// CHECK: ex::by_constant O(high) incomplete
//
// All elements of `items`; what `begin` and `end` do is not known.
// CHECK: ex::iterator O(count(items) + unknown(begin) + unknown(end)) incomplete
//
// `low` can be anything made of the two values, also something negative, so that it counts as well.
// CHECK: ex::by_two_values O(high + low) incomplete
//
// Controls: the same with `=`.
// CHECK: ex::from_negative_assigned O(first + high) incomplete
// CHECK: ex::by_constant_assigned O(high) incomplete
// CHECK: ex::iterator_assigned O(count(items) + unknown(begin) + unknown(end)) incomplete

namespace ex {
template <typename T> void from_negative(T first, int high) {
    for (T i(-first); i < high; ++i) {
    }
}
template <typename T> void from_negative_assigned(T first, int high) {
    for (T i = -first; i < high; ++i) {
    }
}
template <typename T> void by_negative(T first, int high) {
    int const low(-first);
    for (int i = 0; i < high - low; ++i) {
    }
}
template <typename T> void from_constant(int high) {
    for (T i(5); i < high; ++i) {
    }
}
template <typename T> void by_constant(int high) {
    T low(5);
    for (T i = 0; i < high - low; ++i) {
    }
}
template <typename T> void by_constant_assigned(int high) {
    T low = 5;
    for (T i = 0; i < high - low; ++i) {
    }
}
template <typename C> void iterator(C const &items) {
    typename C::const_iterator it(items.begin());
    typename C::const_iterator last(items.end());
    for (; it != last; ++it) {
    }
}
template <typename C> void iterator_assigned(C const &items) {
    typename C::const_iterator it = items.begin();
    typename C::const_iterator last = items.end();
    for (; it != last; ++it) {
    }
}
template <typename T> void by_two_values(int a, int b, int high) {
    T low(a, b);
    for (T i = 0; i < high - low; ++i) {
    }
}
} // namespace ex
