// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Lookups that look as if comparing or hashing a key takes one step, but where other code can run for each key. What
// that costs is not worked out, so the result has to say that something is missing. `total()` goes through a table: a
// result without a sign would leave that out.
//
// The keys are pointers, but the comparator or hash makes a `std::string_view` of each, which looks for the end of the
// text. In the last one, it makes a `Rank`.
//
// CHECK: ex::hash_of_text O(1) incomplete
// CHECK: ex::less_of_text O(log(count(m))) incomplete
// CHECK: ex::less_of_class O(log(count(s))) incomplete
//
// controls: comparing or hashing the pointers themselves, or numbers as another type of number
//
// CHECK: ex::hash_of_pointer O(1) complete
// CHECK: ex::less_of_pointer O(log(count(m))) complete
// CHECK: ex::less_of_number O(log(count(s))) complete
//
// An enum with an operator of its own: the standard comparator calls that one, also for a pair with the enum in it.
//
// CHECK: ex::enum_less O(log(count(s))) incomplete
// CHECK: ex::enum_less_any O(log(count(s))) incomplete
// CHECK: ex::enum_in_pair O(log(count(s))) incomplete
// CHECK: ex::enum_equal O(1) incomplete
//
// the operator is a template, or a friend of the class that the enum is in
//
// CHECK: ex::enum_template O(log(count(s))) incomplete
// CHECK: ex::enum_friend O(log(count(s))) incomplete
//
// a comparator that inherits its function from `std::less`, which calls the operator
//
// CHECK: ex::enum_inherited O(log(count(s))) incomplete
//
// control: an enum next to those, but no operator takes it
//
// CHECK: ex::plain_enum O(log(count(s))) complete
// CHECK: ex::plain_enum_hash O(1) complete
//
// a specialization of `std::hash` in a system header that is not of the standard library
//
// CHECK: ex::system_hash O(1) incomplete
//
// The container passes two keys, so the third argument is the default one, which calls `total()`.
//
// CHECK: ex::default_argument O(log(count(s))) incomplete
// CHECK: ex::default_argument_hash O(1) incomplete
//
// The overload for `int` cannot be called for a constant, so the keys are converted to a `Rank`.
//
// CHECK: ex::other_overload O(log(count(s))) incomplete
//
// control: one function that takes the keys as they are
//
// CHECK: ex::exact O(log(count(s))) complete
//
// any function can be in a `std::function`
//
// CHECK: ex::erased O(log(count(s))*unknown(std::set::key_compare)) incomplete

#include "system_hash.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <set>
#include <string_view>
#include <unordered_set>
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

struct Rank {
    Rank(int x) : value{x + total()} {}
    int value;
};
bool operator<(Rank const &a, Rank const &b) { return a.value < b.value; }

enum class Color { red, green };
enum class Level { low, high };
bool operator<(Level a, Level b) { return static_cast<int>(a) + total() < static_cast<int>(b); }
bool operator==(Level a, Level b) { return static_cast<int>(a) + total() == static_cast<int>(b); }

struct Outer {
    enum class Kind { one, two };
    friend bool operator<(Kind a, Kind b) { return static_cast<int>(a) + total() < static_cast<int>(b); }
};

struct Inherited : std::less<Level> {
    using std::less<Level>::operator();
};

struct DefaultArgument {
    bool operator()(int a, int b, int c = total()) const { return a + c < b + c; }
};
struct DefaultArgumentHash {
    std::size_t operator()(int a, int b = total()) const { return static_cast<std::size_t>(a + b); }
};
struct OtherOverload {
    bool operator()(int &a, int &b) const { return a < b; }
    bool operator()(Rank const &a, Rank const &b) const { return a.value < b.value; }
};
struct Exact {
    bool operator()(int const &a, int b) const { return a > b; }
};
} // namespace ex

namespace generic {
enum class Unit { meter, second };
template <class T> bool operator<(T a, T b) { return static_cast<int>(a) + ex::total() < static_cast<int>(b); }
} // namespace generic

namespace ex {
using TextHashes = std::unordered_set<char const *, std::hash<std::string_view>, std::equal_to<std::string_view>>;
bool hash_of_text(TextHashes const &s, char const *key) { return s.contains(key); }
int less_of_text(std::map<char const *, int, std::less<std::string_view>> &m, char const *key) { return m[key]; }
bool less_of_class(std::set<int, std::less<Rank>> const &s, int key) { return s.contains(key); }
bool hash_of_pointer(std::unordered_set<char const *> const &s, char const *key) { return s.contains(key); }
int less_of_pointer(std::map<char const *, int> &m, char const *key) { return m[key]; }
bool less_of_number(std::set<int, std::less<long>> const &s, int key) { return s.contains(key); }

bool enum_less(std::set<Level> const &s, Level key) { return s.contains(key); }
bool enum_less_any(std::set<Level, std::less<>> const &s, Level key) { return s.contains(key); }
bool enum_in_pair(std::set<std::pair<int, Level>> const &s, std::pair<int, Level> key) { return s.contains(key); }
bool enum_equal(std::unordered_set<Level> const &s, Level key) { return s.contains(key); }
bool enum_template(std::set<generic::Unit> const &s, generic::Unit key) { return s.contains(key); }
bool enum_friend(std::set<Outer::Kind> const &s, Outer::Kind key) { return s.contains(key); }
bool enum_inherited(std::set<Level, Inherited> const &s, Level key) { return s.contains(key); }
bool plain_enum(std::set<Color> const &s, Color key) { return s.contains(key); }
bool plain_enum_hash(std::unordered_set<Color> const &s, Color key) { return s.contains(key); }

bool system_hash(std::unordered_set<other::Id> const &s, other::Id key) { return s.contains(key); }

bool default_argument(std::set<int, DefaultArgument> const &s, int key) { return s.contains(key); }
bool default_argument_hash(std::unordered_set<int, DefaultArgumentHash> const &s, int key) { return s.contains(key); }
bool other_overload(std::set<int, OtherOverload> const &s, int key) { return s.contains(key); }
bool exact(std::set<int, Exact> const &s, int key) { return s.contains(key); }
bool erased(std::set<int, std::function<bool(int, int)>> const &s, int key) { return s.contains(key); }
} // namespace ex
