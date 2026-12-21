// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Gap G12: find, insert and erase on a `std::map` / `std::set` cost the logarithm of the size of the container, not
// something linear in (and named after) the key (power-grid-model: DegreeLookup in sparse_ordering.hpp).
//
// XFAIL: ex::set_find O(log(count(vertices)))
// XFAIL: ex::map_find O(log(count(degrees)))
// XFAIL: ex::set_insert O(log(count(vertices)))
// XFAIL: ex::set_erase O(log(count(vertices)))
// XFAIL: ex::map_erase O(log(count(degrees)))
// once per key
// XFAIL: ex::erase_all O(count(keys)*log(count(degrees)))
// the lookup of DegreeLookup::erase, also through a call in a loop; erasing by iterator is constant (amortized)
// XFAIL: ex::DegreeLookup::erase O(log(count(vertex_to_degree)))
// XFAIL: ex::remove_all O(count(keys)*log(count(vertex_to_degree)))
//
// controls: a search in a vector is linear, appending to it constant
// CHECK: ex::vector_find O(count(values))
// CHECK: ex::vector_append O(count(keys))

#include <algorithm>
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

bool vector_find(std::vector<int> const &values, int u) {
    return std::find(values.begin(), values.end(), u) != values.end();
}
void vector_append(std::vector<int> &values, std::vector<int> const &keys) {
    for (int u : keys) {
        values.push_back(u);
    }
}
} // namespace ex
