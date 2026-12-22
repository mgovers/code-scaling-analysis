// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// `|`: every operand is evaluated once, and an adaptor on the right works on the range on the left. The
// adaptors are called in templates that are never instantiated, where they are matched by name.
//
// a chain of operators on a user type: 41 operands, so doubling the work per operator would never finish
// the operator itself is only declared
// CHECK: ex::all_flags O(unknown(ex::operator|))
// the operands are ordinary expressions: each of them contributes its cost
// CHECK: ex::operand_calls O(count(a) + count(b) + unknown(ex::operator|))
//
// one pass over v for each of the two adaptors
// CHECK: ex::doubled O(count(v) + count(v | transform(...)))
// a search in w for every element of v: the search is about its own range, not about the one on the left. What `begin`
// and `end` of a template parameter cost is not known.
// CHECK: ex::search_per_element O(count(v)*count(w) + count(v)*unknown(begin) + count(v)*unknown(end))
// a function called on the right-hand side does not work on the range on the left
// CHECK: ex::call_on_the_right O(count(w) + unknown(ex::operator|))

#include <algorithm>
#include <vector>

namespace ex {
enum class Flag { a, b };
Flag operator|(Flag, Flag);

Flag all_flags(Flag f) {
    return f | f | f | f | f | f | f | f | f | f | f | f | f | f | f | f | f | f | f | f | f | f | f | f | f | f | f |
           f | f | f | f | f | f | f | f | f | f | f | f | f | f;
}

Flag flag_of(std::vector<int> const &values) {
    for (int value : values) {
        if (value > 0) {
            return Flag::a;
        }
    }
    return Flag::b;
}
Flag operand_calls(std::vector<int> const &a, std::vector<int> const &b) { return flag_of(a) | flag_of(b); }

template <class T> auto doubled(T const &v) {
    return v | transform([](int x) { return 2 * x; }) | filter([](int x) { return x > 0; });
}

template <class T> auto search_per_element(T const &v, T const &w) {
    return v | transform([&](int x) { return find(w.begin(), w.end(), x) != w.end(); });
}

Flag sorted_flag(std::vector<int> &values) {
    std::find(values.begin(), values.end(), 0);
    return Flag::b;
}
Flag call_on_the_right(std::vector<int> &w) { return Flag::a | sorted_flag(w); }
} // namespace ex
