// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Gap G13: in Boost compressed sparse row graph code, a loop over all vertices with a loop over the out-edges of each
// costs vertices + edges, and so does a depth-first search, which visits each vertex once (power-grid-model:
// topology.hpp). `n_vertices` is the number of vertices and `total(...)` of the accessor that
// the function walks, `g.out_edges(...)` or `g.edge_range(...)`, the number of edges.
//
// XFAIL: ex::all_edges_iterators O(n_vertices + total(g.edge_range(...)))
// XFAIL: ex::all_edges_macro O(n_vertices + total(g.edge_range(...)))
// XFAIL: ex::depth_first_stack O(n_vertices + total(g.out_edges(...)))
// XFAIL: ex::depth_first_recursive O(n_vertices + total(g.out_edges(...)))
//
// control: the out-edges as a range
// CHECK: ex::all_edges_range O(n_vertices + total(g.out_edges(...)))

#include <span>
#include <utility>
#include <vector>

// BGL_FORALL_OUTEDGES_T of boost/graph/iteration_macros.hpp, without Boost
#define FORALL_OUTEDGES(U, E, G)                                                                                       \
    for (std::pair<int const *, int const *> range = (G).edge_range(U); range.first != range.second;                   \
         range.first = range.second)                                                                                   \
        for (int E; range.first != range.second ? (E = *range.first, true) : false; ++range.first)

namespace ex {
// the out-edges of vertex v are targets[row_start[v], row_start[v + 1])
struct Graph {
    std::vector<int> row_start;
    std::vector<int> targets;

    std::span<int const> out_edges(int v) const {
        return {targets.data() + row_start[v], targets.data() + row_start[v + 1]};
    }
    std::pair<int const *, int const *> edge_range(int v) const {
        return {targets.data() + row_start[v], targets.data() + row_start[v + 1]};
    }
};

void all_edges_range(Graph const &g, int n_vertices, std::vector<int> &in_degree) {
    for (int v = 0; v < n_vertices; ++v) {
        for (int target : g.out_edges(v)) {
            ++in_degree[target];
        }
    }
}

void all_edges_iterators(Graph const &g, int n_vertices, std::vector<int> &in_degree) {
    for (int v = 0; v < n_vertices; ++v) {
        for (auto [it, end] = g.edge_range(v); it != end; ++it) {
            ++in_degree[*it];
        }
    }
}

void all_edges_macro(Graph const &g, int n_vertices, std::vector<int> &in_degree) {
    for (int v = 0; v < n_vertices; ++v) {
        FORALL_OUTEDGES(v, target, g) { ++in_degree[target]; }
    }
}

void depth_first_stack(Graph const &g, int n_vertices) {
    std::vector<bool> visited(n_vertices);
    std::vector<int> stack;
    for (int source = 0; source < n_vertices; ++source) {
        stack.push_back(source);
        while (!stack.empty()) {
            int const u = stack.back();
            stack.pop_back();
            if (visited[u]) {
                continue;
            }
            visited[u] = true;
            for (int target : g.out_edges(u)) {
                if (!visited[target]) {
                    stack.push_back(target);
                }
            }
        }
    }
}

void visit(Graph const &g, int u, std::vector<bool> &visited) {
    visited[u] = true;
    for (int target : g.out_edges(u)) {
        if (!visited[target]) {
            visit(g, target, visited);
        }
    }
}

void depth_first_recursive(Graph const &g, int n_vertices) {
    std::vector<bool> visited(n_vertices);
    for (int source = 0; source < n_vertices; ++source) {
        if (!visited[source]) {
            visit(g, source, visited);
        }
    }
}
} // namespace ex
