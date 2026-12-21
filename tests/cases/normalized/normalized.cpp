// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Size symbols are printed from the code, which in generic (Boost-style) code is noisy. Casts and template arguments
// are dropped: a CRTP downcast of `this` is named after the derived type, Boost Graph Library iterator types after
// what they iterate (`csr_out_edge_iterator` -> `out_edges`), and library namespaces lose their qualification. A
// member function that only shares its name with a standard algorithm (`equal`) is not a linear algorithm.
//
// CHECK: ex::Summable<ex::values>::sum O(count(values))
// CHECK: ex::crtp_sum O(count(values))
// CHECK: boost::detail::csr_out_edge_iterator<ex::Graph>::edge_sum O(count(out_edges))
// CHECK: ex::edge_sum O(count(edges) + count(out_edges))
// CHECK: ex::count_cast O(n)
// CHECK: ex::sum_registry O(count(Registry::items))
// CHECK: ex::compare_facades O(1)

#include <vector>

namespace ex {

// iterates over the derived object (as Boost's iterator_facade does)
template <class Derived> struct Summable {
    long sum() const {
        long total = 0;
        for (auto v : *static_cast<Derived const *>(this)) {
            total += v;
        }
        return total;
    }
};

struct values : Summable<values> {
    std::vector<int> data;
    auto begin() const { return data.begin(); }
    auto end() const { return data.end(); }
};

long crtp_sum(values const &v) { return v.sum(); }

struct Graph {};
} // namespace ex

namespace boost::detail {
template <class Graph> struct csr_out_edge_iterator {
    std::vector<int> targets;
    auto begin() const { return targets.begin(); }
    auto end() const { return targets.end(); }
    long edge_sum() const {
        long total = 0;
        for (auto t : *static_cast<csr_out_edge_iterator<Graph> const *>(this)) {
            total += t;
        }
        return total;
    }
};
} // namespace boost::detail

namespace ex {
long edge_sum(boost::detail::csr_out_edge_iterator<Graph> const &edges) {
    long total = 0;
    for (auto t : *static_cast<boost::detail::csr_out_edge_iterator<Graph> const *>(&edges)) {
        total += t;
    }
    return total + edges.edge_sum();
}

long count_cast(long n) {
    long total = 0;
    for (int i = 0; i < static_cast<int>(n); ++i) {
        total += i;
    }
    return total;
}

template <class T, int N> struct Registry {
    static inline std::vector<T> items;
};

long sum_registry() {
    long total = 0;
    for (auto x : Registry<int, 4>::items) {
        total += x;
    }
    return total;
}

// a member `equal` that is not std::equal: constant, as its body says
struct Facade {
    int value;
    static bool equal(Facade const &a, Facade const &b) { return a.value == b.value; }
};

bool compare_facades(Facade const &a, Facade const &b) { return Facade::equal(*static_cast<Facade const *>(&a), b); }

} // namespace ex
