// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// find, insert and erase on a `std::map` / `std::set` cost the logarithm of the size of the container, not something
// linear in (and named after) the key (power-grid-model: DegreeLookup in sparse_ordering.hpp).
//
// CHECK: ex::set_find O(log(count(vertices))) complete
// CHECK: ex::map_find O(log(count(degrees))) complete
// CHECK: ex::set_insert O(log(count(vertices))) complete
// CHECK: ex::set_erase O(log(count(vertices))) complete
// CHECK: ex::map_erase O(log(count(degrees))) complete
//
// once per key
//
// CHECK: ex::erase_all O(count(keys)*log(count(degrees))) complete
//
// the lookup of DegreeLookup::erase, also through a call in a loop; erasing by iterator is constant (amortized)
//
// CHECK: ex::DegreeLookup::erase O(log(count(vertex_to_degree))) complete
// CHECK: ex::remove_all O(count(keys)*log(count(vertex_to_degree))) complete
//
// Several elements of a multiset can be equal: count and erase go through all of those. equal_range only finds where
// they begin and end, for a key of the type of the set.
//
// CHECK: ex::multi_count O(log(count(s)) + count(s.equal_range(...))) complete
// CHECK: ex::multi_erase O(log(count(m)) + count(m.equal_range(...))) complete
// CHECK: ex::multi_bounds O(log(count(s))) complete
//
// a key of another type can be equal to several elements, also if those are not equal to each other
//
// CHECK: ex::other_type_count O(log(count(s)) + count(s.equal_range(...))) complete
//
// in each of several sets: the logarithm of the largest, for each of them
//
// CHECK: ex::in_each O(count(sets)*log(max(sets))) complete
//
// An iterator that points at a set in a vector: the size is that of the set `*place`, and not that of the vector. The
// same goes for a pointer, also if it comes from a caller.
//
// CHECK: ex::at_iterator O(log(count(*place))) complete
// CHECK: ex::at_begin O(log(count(*sets))) complete
// CHECK: ex::at_pointer O(log(count(*s))) complete
// CHECK: ex::calls_at_pointer O(log(count(s))) complete
// CHECK: ex::at_first O(log(count(*first))) complete
// CHECK: ex::calls_at_first O(log(count(*sets))) complete
//
// in a loop: the logarithm of the largest, for each of them
//
// CHECK: ex::at_begin_of_each O(count(groups)*log(max(*group))) complete
// CHECK: ex::at_each O(count(sets)*log(max(sets))) complete
//
// controls: a search in a vector is linear, appending to it constant
//
// CHECK: ex::vector_find O(count(values))
// CHECK: ex::vector_append O(count(keys))

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <vector>

namespace ex {
bool set_find(std::set<int> const &vertices, int u) { return vertices.find(u) != vertices.end(); }
bool map_find(std::map<int, int> const &degrees, int u) { return degrees.find(u) != degrees.end(); }
void set_insert(std::set<int> &vertices, int u) { vertices.insert(u); }
void set_erase(std::set<int> &vertices, int u) { vertices.erase(u); }
void map_erase(std::map<int, int> &degrees, int u) { degrees.erase(u); }

void erase_all(std::map<int, int> &degrees, std::vector<int> const &keys) {
    for (int u : keys) {
        degrees.erase(u);
    }
}

class DegreeLookup {
  public:
    void erase(int u) {
        auto vertex = vertex_to_degree.find(u);
        if (vertex != vertex_to_degree.end()) {
            vertex_to_degree.erase(vertex);
        }
    }

  private:
    std::map<int, int> vertex_to_degree;
};

void remove_all(DegreeLookup &lookup, std::vector<int> const &keys) {
    for (int u : keys) {
        lookup.erase(u);
    }
}

int multi_count(std::multiset<int> const &s, int x) { return static_cast<int>(s.count(x)); }
void multi_erase(std::multimap<int, int> &m, int x) { m.erase(x); }
int multi_bounds(std::multiset<int> const &s, int x) {
    return *s.equal_range(x).first + *s.lower_bound(x) + *s.upper_bound(x);
}
int other_type_count(std::set<long, std::less<>> const &s, int x) { return static_cast<int>(s.count(x)); }
int in_each(std::vector<std::set<int>> const &sets, int x) {
    int n = 0;
    for (auto const &s : sets) {
        n += s.contains(x) ? 1 : 0;
    }
    return n;
}
bool at_iterator(std::vector<std::set<int>> const &sets, int x) {
    auto place = sets.begin();
    return place->contains(x);
}
bool at_begin(std::vector<std::set<int>> const &sets, int x) { return sets.begin()->contains(x); }
bool at_pointer(std::set<int> const *s, int x) { return s->contains(x); }
bool calls_at_pointer(std::set<int> const &s, int x) { return at_pointer(&s, x); }
bool at_first(std::vector<std::set<int>>::const_iterator first, int x) { return first->contains(x); }
bool calls_at_first(std::vector<std::set<int>> const &sets, int x) { return at_first(sets.begin(), x); }
int at_each(std::vector<std::set<int>> const &sets, int x) {
    int n = 0;
    for (auto place = sets.begin(); place != sets.end(); ++place) {
        n += place->contains(x) ? 1 : 0;
    }
    return n;
}
int at_begin_of_each(std::vector<std::vector<std::set<int>>> const &groups, int x) {
    int n = 0;
    for (auto const &group : groups) {
        n += group.begin()->contains(x) ? 1 : 0;
    }
    return n;
}

bool vector_find(std::vector<int> const &values, int u) {
    return std::find(values.begin(), values.end(), u) != values.end();
}
void vector_append(std::vector<int> &values, std::vector<int> const &keys) {
    for (int u : keys) {
        values.push_back(u);
    }
}
} // namespace ex
