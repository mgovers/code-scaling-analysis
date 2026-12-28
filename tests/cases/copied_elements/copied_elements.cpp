// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Where a copy and a lookup in a map or set meet: both cost something, and each is there once.
//
// `m[k] = v` finds the element in log(count(m)), or constant on average with a hash, and copies `v` into it.
//
// CHECK: ex::assigns O(count(v) + log(count(m))) complete
// CHECK: ex::assigns_hashed O(count(v)) complete
// CHECK: ex::assigns_in_loop O(count(v)*n + log(count(m))*n) complete
// CHECK: ex::pushes O(count(v) + log(count(m))) complete
// moving it is constant
// CHECK: ex::moves O(log(count(m))) complete
//
// To add an element, the library copies it, which is listed. A copy that the function makes for that is counted.
//
// CHECK: ex::inserts O(log(count(s))) incomplete
// CHECK: ex::inserts_copy O(count(v) + log(count(s))) incomplete
// CHECK: ex::emplaces O(log(count(m))) incomplete
// the same if the copy is made by a constructor or a comparator of the user, that the library calls
// CHECK: ex::inserts_own O(log(count(s))) incomplete
// CHECK: ex::finds_by_copy O(log(count(s))) incomplete
//
// A map of m elements is copied for each lookup, or once. Destroying the copy goes through it too, which is listed.
//
// CHECK: ex::copies_for_each O(count(m)*n + log(count(copy))*n) incomplete
// CHECK: ex::copies_once O(count(m) + log(count(copy))*n) incomplete
// a copy in a function that is called is only listed
// CHECK: ex::finds_in_copy O(log(count(copied(...)))) incomplete

#include <map>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ex {
using Row = std::vector<int>;

void assigns(std::map<int, Row> &m, int k, Row const &v) { m[k] = v; }
void assigns_hashed(std::unordered_map<int, Row> &m, int k, Row const &v) { m[k] = v; }
void assigns_in_loop(std::map<int, Row> &m, int n, Row const &v) {
    for (int i = 0; i < n; ++i) {
        m[i] = v;
    }
}
void pushes(std::map<int, std::vector<Row>> &m, int k, Row const &v) { m[k].push_back(v); }
void moves(std::map<int, Row> &m, int k, Row &v) { m[k] = std::move(v); }

void inserts(std::set<Row> &s, Row const &v) { s.insert(v); }
void inserts_copy(std::set<Row> &s, Row const &v) { s.insert(Row(v)); }
void emplaces(std::map<int, Row> &m, int k, Row const &v) { m.emplace(k, v); }
struct Own {
    Row row;
    Own(Own const &other) : row(other.row) {}
    bool operator<(Own const &other) const { return row.size() < other.row.size(); }
};
void inserts_own(std::set<Own> &s, Own const &x) { s.insert(x); }
struct ByCopy {
    Row weights;
    bool operator()(int a, int b) const {
        Row const copy = weights;
        return copy[a] < copy[b];
    }
};
bool finds_by_copy(std::set<int, ByCopy> const &s, int k) { return s.contains(k); }

long copies_for_each(std::map<int, int> const &m, int n) {
    long found = 0;
    for (int i = 0; i < n; ++i) {
        std::map<int, int> const copy = m;
        found += copy.count(i);
    }
    return found;
}
long copies_once(std::map<int, int> const &m, int n) {
    long found = 0;
    std::map<int, int> const copy = m;
    for (int i = 0; i < n; ++i) {
        found += copy.count(i);
    }
    return found;
}
std::map<int, int> copied(std::map<int, int> const &m) { return m; }
long finds_in_copy(std::map<int, int> const &m, int k) { return copied(m).count(k); }
} // namespace ex
