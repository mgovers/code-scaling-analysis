// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What runs for a key depends on the version of C++. Up to C++17, a pair is compared with the `<` of its parts, so the
// operator of the enum runs in each step of the tree. It goes through a table, so it is unknown in terms of the caller.
// In C++23 it does not run, see `enum_in_pair` in the case unproven_keys.
//
// OPTION: std=c++17
//
// CHECK: ex::enum_in_pair O(log(count(s))*unknown(ex::operator<)) incomplete
//
// control: an enum without an operator
//
// CHECK: ex::plain_enum_in_pair O(log(count(s))) complete

#include <set>
#include <utility>
#include <vector>

namespace ex {
std::vector<int> table;
enum class Level { low, high };
bool operator<(Level a, Level b) {
    int sum = 0;
    for (int const x : table) {
        sum += x;
    }
    return static_cast<int>(a) + sum < static_cast<int>(b);
}
enum class Color { red, green };

bool enum_in_pair(std::set<std::pair<int, Level>> const &s, std::pair<int, Level> key) { return s.count(key) != 0; }
bool plain_enum_in_pair(std::set<std::pair<int, Color>> const &s, std::pair<int, Color> key) {
    return s.count(key) != 0;
}
} // namespace ex
