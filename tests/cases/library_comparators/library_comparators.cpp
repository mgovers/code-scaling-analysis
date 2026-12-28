// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A comparator from the header of a library, see library.hpp. Its code is not analyzed like the code of the user, but
// what it runs is a part of each step in the tree. If it is not certain what that is, the result has to say that
// something is missing.
//
// The library calls functions of the user, some of which are not visible as a call. Each goes through a table, so it is
// unknown in terms of the caller.
//
// CHECK: ex::in_array O(log(count(s))*unknown(ex::Slow::Slow)) incomplete
// CHECK: ex::in_binding O(log(count(s))*unknown(ex::Both::get)) incomplete
// CHECK: ex::in_check O(log(count(s))*unknown(ex::Fails::fail)) incomplete
//
// which function of the derived classes this runs is not known
//
// CHECK: ex::in_override O(log(count(s))*unknown(std::set::key_compare)) incomplete
//
// other code that hides what runs
//
// CHECK: ex::at_end_of_scope O(log(count(s))) incomplete
// CHECK: ex::in_handler O(log(count(s))) incomplete
// CHECK: ex::in_throw O(log(count(s))) incomplete
// CHECK: ex::in_nested_throw O(log(count(s))) incomplete
// CHECK: ex::in_assembly O(log(count(s))) incomplete
//
// The library has a loop or a recursion, or looks something up in another set. These are not steps in the set that is
// searched.
//
// CHECK: ex::with_loop O(log(count(s))) incomplete
// CHECK: ex::with_jump O(log(count(s))) incomplete
// CHECK: ex::with_recursion O(log(count(s))) incomplete
// CHECK: ex::with_other_set O(log(count(s))) incomplete
//
// controls: one that only compares, and one that runs a function of the user that is constant
//
// CHECK: ex::compares O(log(count(s))) complete
// CHECK: ex::in_array_plain O(log(count(s))) complete

#include "library.hpp"

#include <cstddef>
#include <set>
#include <utility>
#include <vector>

namespace ex {
std::vector<int> table;
int total() {
    int sum = 0;
    for (int const x : table) {
        sum += x;
    }
    return sum;
}

struct Slow {
    int value;
    Slow() : value{total()} {}
};
struct Fast {
    int value;
    Fast() : value{1} {}
};
struct Both {
    template <std::size_t i> int get() const { return total(); }
};
struct Fails {
    [[noreturn]] static void fail() { throw total(); }
};
struct SlowThrown {
    SlowThrown() { total(); }
};
struct Thrown {
    Thrown() = default;
    Thrown(Thrown const &) { total(); }
};
struct Derived : library::Base {
    int value(int x) const override { return x + total(); }
};
} // namespace ex

template <> struct std::tuple_size<ex::Both> : std::integral_constant<std::size_t, 2> {};
template <std::size_t i> struct std::tuple_element<i, ex::Both> {
    using type = int;
};

namespace ex {
template <class Compare> using Set = std::set<int, Compare>;

bool in_array(Set<library::InArray<Slow>> const &s, int key) { return s.contains(key); }
bool in_binding(Set<library::InBinding<Both>> const &s, int key) { return s.contains(key); }
bool in_check(Set<library::InCheck<Fails>> const &s, int key) { return s.contains(key); }
bool in_override(Set<library::InOverride<Derived>> const &s, int key) { return s.contains(key); }
bool at_end_of_scope(Set<library::AtEndOfScope> const &s, int key) { return s.contains(key); }
bool in_handler(Set<library::InHandler<Thrown>> const &s, int key) { return s.contains(key); }
bool in_throw(Set<library::InThrow<SlowThrown>> const &s, int key) { return s.contains(key); }
bool in_nested_throw(Set<library::InNestedThrow<Thrown>> const &s, int key) { return s.contains(key); }
bool in_assembly(Set<library::InAssembly> const &s, int key) { return s.contains(key); }

bool with_loop(Set<library::WithLoop> const &s, int key) { return s.contains(key); }
bool with_jump(Set<library::WithJump> const &s, int key) { return s.contains(key); }
bool with_recursion(Set<library::WithRecursion> const &s, int key) { return s.contains(key); }
bool with_other_set(Set<library::WithOtherSet> const &s, int key) { return s.contains(key); }

bool compares(Set<library::Compares> const &s, int key) { return s.contains(key); }
bool in_array_plain(Set<library::InArray<Fast>> const &s, int key) { return s.contains(key); }
} // namespace ex
