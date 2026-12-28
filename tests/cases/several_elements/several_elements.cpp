// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Several elements of an associative container at once. These are not constant or logarithmic: a range of m elements
// takes at least m steps to insert, and removing, assigning or merging go through all elements. The tool does not work
// out those costs, so the result has to say that they are missing.
//
// CHECK: ex::inserts_range O(1) incomplete
// CHECK: ex::inserts_part_of_map O(1) incomplete
// CHECK: ex::inserts_list O(1) incomplete
// CHECK: ex::inserts_hashed_range O(1) incomplete
// CHECK: ex::erases_range O(1) incomplete
// CHECK: ex::erases_hashed_range O(1) incomplete
// CHECK: ex::clears O(1) incomplete
// CHECK: ex::clears_hashed O(1) incomplete
// CHECK: ex::assigns O(1) incomplete
// CHECK: ex::merges O(1) incomplete
//
// Copying is worked out: it makes each of the elements once. Destroying the copy goes through them too, and is listed.
//
// CHECK: ex::copies O(count(s)) incomplete
//
// All elements that are equal to a key of another type. For such a key, the tree goes through them to find the last
// one.
//
// CHECK: ex::range_of_other_type O(1) incomplete
//
// one element, but it is moved in and out as a node, which the tool does not know
//
// CHECK: ex::extracts O(1) incomplete
//
// This one is known: it is an algorithm that looks at every element once, and removing one by its iterator is constant.
//
// CHECK: ex::erases_if O(count(s)) complete
//
// controls: one element, also with a hint of where it belongs, which can be wrong
//
// CHECK: ex::inserts_one O(log(count(s))) complete
// CHECK: ex::inserts_with_hint O(log(count(m))) complete
// CHECK: ex::erases_one O(1) complete

#include <functional>
#include <map>
#include <set>
#include <unordered_set>
#include <vector>

namespace ex {
void inserts_range(std::set<int> &s, std::vector<int> const &v) { s.insert(v.begin(), v.end()); }
// the first iterator has the type of a hint
void inserts_part_of_map(std::map<int, int> &m, std::map<int, int> const &other) {
    m.insert(other.begin(), other.end());
}
void inserts_list(std::set<int> &s, int a, int b) { s.insert({a, b}); }
void inserts_hashed_range(std::unordered_set<int> &s, std::vector<int> const &v) { s.insert(v.begin(), v.end()); }
void erases_range(std::set<int> &s) { s.erase(s.begin(), s.end()); }
void erases_hashed_range(std::unordered_set<int> &s) { s.erase(s.begin(), s.end()); }
void clears(std::set<int> &s) { s.clear(); }
void clears_hashed(std::unordered_set<int> &s) { s.clear(); }
void copies(std::set<int> const &s) { std::set<int> const other = s; }
void assigns(std::set<int> &s, std::set<int> const &other) { s = other; }
void merges(std::set<int> &s, std::set<int> &other) { s.merge(other); }
long range_of_other_type(std::multiset<long, std::less<>> const &s, int x) { return *s.equal_range(x).first; }
void extracts(std::set<int> &s, int x) { s.extract(x); }
void erases_if(std::set<int> &s) {
    std::erase_if(s, [](int x) { return x > 0; });
}

void inserts_one(std::set<int> &s, int x) { s.insert(x); }
void inserts_with_hint(std::map<int, int> &m, int x) { m.insert(m.end(), {x, x}); }
void erases_one(std::set<int> &s) { s.erase(s.begin()); }
} // namespace ex
