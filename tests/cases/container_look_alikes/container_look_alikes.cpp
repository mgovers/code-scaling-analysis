// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Functions that look like a lookup in a map or set of the standard library, but are something else, or not known to be
// one.
//
// A class of the user with the name of a container: its functions cost what their code says.
//
// CHECK: ex::own_set O(count(values)) complete
// CHECK: ex::own_find O(x) complete
//
// one that is only declared
//
// CHECK: ex::declared_only O(unknown(ex::map::find)) incomplete
//
// A class that is derived from a container: its own `find` hides the other one.
//
// CHECK: ex::hiding_find O(x) complete
//
// but what it inherits, and calls itself, is the one of the container
//
// CHECK: ex::inherited_count O(log(count(s))) complete
// CHECK: ex::inherited_find O(log(count(s))) complete
//
// A specialization of `std::set` by the user is in namespace std, but it is not the class of the library. Its function
// is known by name only: it counts as an algorithm. Too high, and it says that something is missing.
//
// CHECK: ex::special_set O(count(s)) incomplete
//
// Before a template is instantiated, it is not known which function runs.
//
// CHECK: ex::never_used O(count(container)) incomplete
// CHECK: ex::never_used_set O(count(s)) incomplete
//
// afterwards it is
//
// CHECK: ex::used<std::set<int>> O(log(count(container))) complete
// CHECK: ex::used<ex::Table> O(k) complete
//
// `std::find` goes through the tree from one element to the next.
//
// CHECK: ex::algorithm O(count(s)) complete

#include <algorithm>
#include <set>
#include <vector>

namespace ex {
struct set {
    std::vector<int> values;
    bool contains(int x) const {
        int n = 0;
        for (int const value : values) {
            n += value == x ? 1 : 0;
        }
        return n > 0;
    }
};
struct Table {
    int find(int k) const {
        int sum = 0;
        for (int i = 0; i < k; ++i) {
            sum += i;
        }
        return sum;
    }
    int count(int k) const { return find(k); }
};
struct map {
    int find(int x) const;
};
struct Hiding : std::set<int> {
    int find(int k) const {
        int sum = 0;
        for (int i = 0; i < k; ++i) {
            sum += i;
        }
        return sum;
    }
};
struct Special {
    int value;
};
} // namespace ex

template <> struct std::set<ex::Special> {
    int find(int k) const {
        int sum = 0;
        for (int i = 0; i < k; ++i) {
            sum += i;
        }
        return sum;
    }
};

namespace ex {
bool own_set(set const &s, int x) { return s.contains(x); }
int own_find(Table const &t, int x) { return t.find(x); }
int declared_only(map const &m, int x) { return m.find(x); }

int hiding_find(Hiding const &s, int x) { return s.find(x); }
int inherited_count(Hiding const &s, int x) { return static_cast<int>(s.count(x)); }
bool inherited_find(Hiding const &s, int x) { return s.std::set<int>::find(x) != s.end(); }

int special_set(std::set<Special> const &s, int x) { return s.find(x); }

template <class T> auto never_used(T const &container, int k) { return container.count(k); }
template <class T> auto never_used_set(std::set<T> const &s, T const &k) { return s.count(k); }
template <class T> int used(T const &container, int k) { return static_cast<int>(container.count(k)); }
int uses(std::set<int> const &s, Table const &t) { return used(s, 1) + used(t, 1); }

bool algorithm(std::set<int> const &s, int x) { return std::find(s.begin(), s.end(), x) != s.end(); }
} // namespace ex
