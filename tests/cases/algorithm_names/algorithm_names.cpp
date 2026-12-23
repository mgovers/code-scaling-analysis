// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Standard algorithms are matched by name, but a member function with the same name can be something else.
//
// a tree lookup is logarithmic, a hash lookup constant (on average)
// CHECK: ex::set_find O(log(count(s))) complete
// CHECK: ex::map_count O(log(count(m))) complete
// CHECK: ex::unordered_find O(1) complete
// a user's own `count` is what its body says, also when the call is in a template
// CHECK: ex::user_count O(1)
// CHECK: ex::template_user_count O(1)
//
// control: the algorithm of that name is linear
// CHECK: ex::algorithm_find O(count(v))

#include <algorithm>
#include <map>
#include <set>
#include <unordered_set>
#include <vector>

namespace ex {
struct Table {
    int count(int k) const { return k; }
};

int user_count(Table const &t, int k) { return t.count(k); }
template <class T> int template_user_count(T const &, Table const &t) { return t.count(1); }

bool set_find(std::set<int> const &s) { return s.find(1) != s.end(); }
auto map_count(std::map<int, int> const &m) { return m.count(1); }
bool unordered_find(std::unordered_set<int> const &s) { return s.find(1) != s.end(); }

bool algorithm_find(std::vector<int> const &v) { return std::find(v.begin(), v.end(), 1) != v.end(); }
} // namespace ex
