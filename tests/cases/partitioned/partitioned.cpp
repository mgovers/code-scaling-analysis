// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A loop over a partition of a sequence (rows of a sparse matrix, the parts of a split vector) visits every element
// once, so the nested loops are linear in the total number of elements, not quadratic. A nested loop that does not
// depend on the outer loop variable stays a product.
//
// CHECK: ex::sum_nested O(count(groups) + total(groups))
// CHECK: ex::sum_per_bus O(count(per_bus) + total(load_gens))
// CHECK: ex::sum_per_bus_via_call O(count(per_bus) + total(items))
// CHECK: ex::sum_csr O(n_groups + total(indptr[...]))
// CHECK: ex::split_and_rejoin O(count(parts) + count(values) + total(parts))
// CHECK: ex::sum_squares_per_row O(max(indptr[...])*total(indptr[...]) + n_groups)
// CHECK: ex::count_all_pairs O(count(groups)^2)
// CHECK: ex::cross_product O(count(groups)*count(others))

#include <cstddef>
#include <span>
#include <utility>
#include <vector>

namespace ex {

// nested vectors: a "sparse list" of lists
long sum_nested(std::vector<std::vector<int>> const &groups) {
    long total = 0;
    for (auto const &group : groups) {
        for (auto value : group) {
            total += value;
        }
    }
    return total;
}

// structured bindings: buses * (load_gens per bus) = total number of load_gens
long sum_per_bus(std::vector<std::pair<int, std::vector<int>>> const &per_bus) {
    long total = 0;
    for (auto const &[bus, load_gens] : per_bus) {
        total += bus;
        for (auto load_gen : load_gens) {
            total += load_gen;
        }
    }
    return total;
}

// the partition is passed to a function that loops over it: still the total, not a product
long sum_items(std::vector<int> const &items) {
    long total = 0;
    for (auto item : items) {
        total += item;
    }
    return total;
}

long sum_per_bus_via_call(std::vector<std::pair<int, std::vector<int>>> const &per_bus) {
    long total = 0;
    for (auto const &[bus, items] : per_bus) {
        total += sum_items(items);
    }
    return total;
}

// compressed sparse row: group g owns data[indptr[g], indptr[g + 1])
long sum_csr(std::span<int const> indptr, std::span<int const> data, int n_groups) {
    long total = 0;
    for (int g = 0; g < n_groups; ++g) {
        for (int k = indptr[g]; k < indptr[g + 1]; ++k) {
            total += data[k];
        }
    }
    return total;
}

// split a vector into parts, then join the parts again
std::vector<int> split_and_rejoin(std::span<int const> values, std::size_t chunk) {
    std::vector<std::vector<int>> parts;
    for (auto value : values) {
        if (parts.empty() || parts.back().size() == chunk) {
            parts.emplace_back();
        }
        parts.back().push_back(value);
    }

    std::vector<int> joined;
    for (auto const &part : parts) {
        for (auto value : part) {
            joined.push_back(value);
        }
    }
    return joined;
}

// two nested loops over the same row: per row len^2, so at most nnz * longest row
long sum_squares_per_row(std::span<int const> indptr, std::span<int const> data, int n_groups) {
    long total = 0;
    for (int g = 0; g < n_groups; ++g) {
        for (int a = indptr[g]; a < indptr[g + 1]; ++a) {
            for (int b = indptr[g]; b < indptr[g + 1]; ++b) {
                total += data[a] * data[b];
            }
        }
    }
    return total;
}

// controls: the inner loop does not walk a partition of the outer one
long count_all_pairs(std::vector<std::vector<int>> const &groups) {
    long pairs = 0;
    for (auto const &a : groups) {
        for (auto const &b : groups) {
            pairs += a.size() == b.size();
        }
    }
    return pairs;
}

long cross_product(std::vector<std::vector<int>> const &groups, std::vector<int> const &others) {
    long total = 0;
    for (auto const &group : groups) {
        for (auto other : others) {
            total += other;
        }
    }
    return total;
}

} // namespace ex
