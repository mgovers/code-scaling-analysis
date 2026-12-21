// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Gap G3: `std::ranges::` algorithms are function objects and cost O(1), and binary searches have no log class.
//
// XFAIL: ex::sort O(count(v)*log(count(v)))
// XFAIL: ex::fill O(count(v))
// XFAIL: ex::any_positive O(count(v))
// XFAIL: ex::ranges_binary_search O(log(count(v)))
// XFAIL: ex::iterator_lower_bound O(log(count(v)))
// every row once and every element of every row once, as in a range-for over a range-for (see tests/cases/partitioned);
// the callable is a lambda, a variable holding one, or a function
// XFAIL: ex::clear_rows O(count(rows) + total(rows))
// XFAIL: ex::clear_rows_variable O(count(rows) + total(rows))
// XFAIL: ex::clear_rows_function O(count(rows) + total(rows))
//
// controls: the iterator algorithms
// CHECK: ex::iterator_sort O(count(v)*log(count(v)))
// CHECK: ex::iterator_fill O(count(v))

#include <algorithm>
#include <vector>

namespace ex {
void sort(std::vector<int> &v) { std::ranges::sort(v); }
void fill(std::vector<int> &v) { std::ranges::fill(v, 0); }
bool any_positive(std::vector<int> const &v) {
    return std::ranges::any_of(v, [](int e) { return e > 0; });
}
bool ranges_binary_search(std::vector<int> const &v, int x) { return std::ranges::binary_search(v, x); }
bool iterator_lower_bound(std::vector<int> const &v, int x) {
    return std::lower_bound(v.begin(), v.end(), x) != v.end();
}

void clear_rows(std::vector<std::vector<int>> &rows) {
    std::ranges::for_each(rows, [](std::vector<int> &row) {
        for (int &e : row) {
            e = 0;
        }
    });
}

void clear_rows_variable(std::vector<std::vector<int>> &rows) {
    auto clear = [](std::vector<int> &row) {
        for (int &e : row) {
            e = 0;
        }
    };
    std::ranges::for_each(rows, clear);
}

void clear_row(std::vector<int> &row) {
    for (int &e : row) {
        e = 0;
    }
}
void clear_rows_function(std::vector<std::vector<int>> &rows) { std::ranges::for_each(rows, clear_row); }

void iterator_sort(std::vector<int> &v) { std::sort(v.begin(), v.end()); }
void iterator_fill(std::vector<int> &v) { std::fill(v.begin(), v.end(), 0); }
} // namespace ex
