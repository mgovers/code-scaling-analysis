// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A loop over rows that also changes them. If the row that was just walked moves on, or is added to the next one, every
// iteration walks a long row, and not each row once. In an answer, `count(row)` stands for the longest row, and
// `offsets[...]` for the largest offset.
//
// Known gaps: the total is too low, and nothing says so. A loop over the elements does not see a change by the name of
// the container, by another name, or in a function.
//
// XFAIL: ex::swaps_next O(count(row)*count(rows)) complete
// XFAIL: ex::swaps_in_function O(count(row)*count(rows)) complete
// XFAIL: ex::swaps_by_other_name O(count(row)*count(rows)) complete
//
// Row i gets all numbers of the rows before it, so its size at the start says nothing. Together at most all numbers for
// every row.
//
// XFAIL: ex::grows_next O(count(rows)*total(rows))
//
// A lambda from before the loop sets the index back, so every iteration walks row 0.
//
// XFAIL: ex::lambda_from_before O(n*offsets[...]) complete
//
// control: a loop over the index sees the same change
//
// CHECK: ex::swaps_by_index O(count(rows)*count(rows[...])) complete
//
// Loops that name the container and only read it. Closing the gaps must not cost them their total.
//
// CHECK: ex::every_pair O(count(rows)*total(rows) + count(rows)^2) complete
// CHECK: ex::names_first O(count(rows) + total(rows)) complete
// CHECK: ex::compares_with_begin O(count(rows) + total(rows)) complete
//
// Every edge that is walked adds at most the way back, which is only walked if it is added to a later node, and then
// its own way back goes to an earlier one: at most twice all edges. No node is next to itself.
//
// CHECK: ex::adds_way_back O(count(neighbors) + log(count(neighbors))*total(adjacent)) complete

#include <cstddef>
#include <map>
#include <utility>
#include <vector>

namespace ex {
using Row = std::vector<int>;
using Rows = std::vector<Row>;

int swaps_next(Rows &rows) {
    int sum = 0;
    std::size_t next = 1;
    for (auto &row : rows) {
        for (int value : row) {
            sum += value;
        }
        if (next < rows.size()) {
            std::swap(rows[next - 1], rows[next]);
        }
        ++next;
    }
    return sum;
}

void swap_with_previous(Rows &rows, std::size_t i) {
    if (i < rows.size()) {
        std::swap(rows[i - 1], rows[i]);
    }
}

int swaps_in_function(Rows &rows) {
    int sum = 0;
    std::size_t next = 1;
    for (auto &row : rows) {
        for (int value : row) {
            sum += value;
        }
        swap_with_previous(rows, next);
        ++next;
    }
    return sum;
}

int swaps_by_other_name(Rows &rows) {
    int sum = 0;
    std::size_t next = 1;
    auto &same = rows;
    for (auto &row : rows) {
        for (int value : row) {
            sum += value;
        }
        if (next < same.size()) {
            std::swap(same[next - 1], same[next]);
        }
        ++next;
    }
    return sum;
}

int grows_next(Rows &rows) {
    int sum = 0;
    std::size_t next = 1;
    for (auto &row : rows) {
        for (int value : row) {
            sum += value;
        }
        if (next < rows.size()) {
            rows[next].insert(rows[next].end(), row.begin(), row.end());
        }
        ++next;
    }
    return sum;
}

int lambda_from_before(std::vector<int> const &offsets, std::vector<int> const &values, int n) {
    int sum = 0;
    int current = 0;
    int shift = 0;
    auto const go_back = [&] { shift = -current; };
    for (int i = 0; i < n; ++i) {
        current = i;
        go_back();
        for (int k = offsets[i + shift]; k < offsets[i + shift + 1]; ++k) {
            sum += values[k];
        }
    }
    return sum;
}

int swaps_by_index(Rows &rows) {
    int sum = 0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        for (int value : rows[i]) {
            sum += value;
        }
        if (i + 1 < rows.size()) {
            std::swap(rows[i], rows[i + 1]);
        }
    }
    return sum;
}

int every_pair(Rows &rows) {
    int sum = 0;
    for (auto &left : rows) {
        for (auto &right : rows) {
            for (int value : right) {
                sum += value * static_cast<int>(left.size());
            }
        }
    }
    return sum;
}

int names_first(Rows &rows) {
    int sum = 0;
    for (auto &row : rows) {
        auto &first = rows[0];
        for (int value : row) {
            sum += value * static_cast<int>(first.size());
        }
    }
    return sum;
}

int compares_with_begin(Rows &rows) {
    int sum = 0;
    for (auto it = rows.begin(); it != rows.end(); ++it) {
        if (it != rows.begin()) {
            ++sum;
        }
        for (int value : *it) {
            sum += value;
        }
    }
    return sum;
}

void adds_way_back(std::map<int, Row> &neighbors) {
    for (auto &[node, adjacent] : neighbors) {
        for (int other : adjacent) {
            neighbors[other].push_back(node);
        }
    }
}
} // namespace ex
