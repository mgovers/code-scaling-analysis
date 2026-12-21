// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Gap G5: iterator loops and Boost Graph Library macro loops have no size (power-grid-model: y_bus.hpp, topology.hpp).
//
// XFAIL: ex::forward O(count(v))
// XFAIL: ex::backward O(count(v))
// XFAIL: ex::rows O(count(groups) + total(groups))
// the macro is two `for` statements but one loop over the vertices; `count(vertices(...))` is the range it iterates
// XFAIL: ex::all_vertices O(count(vertices(...)))
//
// control: an index loop ending on `!=`
// CHECK: ex::index O(n)

#include <utility>
#include <vector>

// BGL_FORALL_VERTICES_T of boost/graph/iteration_macros.hpp, without Boost
#define FORALL_VERTICES(VNAME, GNAME, GraphType)                                                                       \
    for (std::pair<GraphType::vertex_iterator, GraphType::vertex_iterator> range = vertices(GNAME);                    \
         range.first != range.second; range.first = range.second)                                                      \
        for (GraphType::vertex_descriptor VNAME; range.first != range.second ? (VNAME = *range.first, true) : false;   \
             ++range.first)

namespace ex {
void forward(std::vector<int> &v) {
    for (auto it = v.begin(); it != v.end(); ++it) {
        *it = 0;
    }
}

void backward(std::vector<int> &v) {
    for (auto it = v.rbegin(); it != v.rend(); ++it) {
        *it = 0;
    }
}

void rows(std::vector<std::vector<int>> &groups) {
    for (auto group = groups.begin(); group != groups.end(); ++group) {
        for (auto it = group->begin(); it != group->end(); ++it) {
            *it = 0;
        }
    }
}

struct Graph {
    using vertex_descriptor = int;
    using vertex_iterator = int const *;
    std::vector<int> ids;
};
std::pair<Graph::vertex_iterator, Graph::vertex_iterator> vertices(Graph const &graph) {
    return {graph.ids.data(), graph.ids.data() + graph.ids.size()};
}

void all_vertices(Graph const &graph, std::vector<int> &color) {
    FORALL_VERTICES(v, graph, Graph) { color[v] = 0; }
}

void index(int n) {
    for (int i = 0; i != n; ++i) {
    }
}
} // namespace ex
