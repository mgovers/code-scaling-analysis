// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// An algorithm with a lambda is a loop over its range: the parameter of the lambda is an element of the range, like the
// variable of a range-for (see tests/cases/partitioned and repeated_partitions).
//
// every row once, and every element of every row once
// CHECK: ex::clear_rows O(count(rows) + total(rows))
// CHECK: ex::clear_rows_via_call O(count(rows) + total(rows))
// CHECK: ex::clear_rows_generic O(count(rows) + total(rows))
// CHECK: ex::clear_rows_nested O(count(rows) + total(rows))
// T times all of it
// CHECK: ex::clear_rows_repeated O(T*count(rows) + T*total(rows))
// a loop that does not depend on the row is a product
// CHECK: ex::count_per_row O(count(rows)*n)
// a row is compared about log(count(rows)) times or more, so its size does not add up to a total over the comparisons
// CHECK: ex::sort_by_sum O(count(a)*count(rows)*log(count(rows)) + count(b)*count(rows)*log(count(rows)))
//
// without a type for `v` or an operator to find, the `|` is unknown, and so is the range of `transform`: a placeholder
// CHECK: ex::unknown_range O(count(range)*count(w))

#include <algorithm>
#include <vector>

namespace ex {
using Row = std::vector<int>;
using Rows = std::vector<Row>;

void clear_rows(Rows &rows) {
    std::for_each(rows.begin(), rows.end(), [](Row &row) {
        for (int &x : row) {
            x = 0;
        }
    });
}

void clear_row(Row &row) {
    for (int &x : row) {
        x = 0;
    }
}
void clear_rows_via_call(Rows &rows) {
    std::for_each(rows.begin(), rows.end(), [](Row &row) { clear_row(row); });
}

void clear_rows_generic(Rows &rows) {
    std::for_each(rows.begin(), rows.end(), [](auto &row) {
        for (int &x : row) {
            x = 0;
        }
    });
}

void clear_rows_nested(Rows &rows) {
    std::for_each(rows.begin(), rows.end(),
                  [](Row &row) { std::for_each(row.begin(), row.end(), [](int &x) { x = 0; }); });
}

void clear_rows_repeated(Rows &rows, int T) {
    for (int t = 0; t < T; ++t) {
        clear_rows(rows);
    }
}

void count_per_row(Rows &rows, int n) {
    std::for_each(rows.begin(), rows.end(), [n](Row &row) {
        for (int i = 0; i < n; ++i) {
            row[0] += i;
        }
    });
}

int sum(Row const &row) {
    int result = 0;
    for (int x : row) {
        result += x;
    }
    return result;
}
void sort_by_sum(Rows &rows) {
    std::sort(rows.begin(), rows.end(), [](Row const &a, Row const &b) { return sum(a) < sum(b); });
}

template <class T> auto unknown_range(T const &v, std::vector<int> const &w) {
    return v | transform([&](int x) { return std::count(w.begin(), w.end(), x); });
}
} // namespace ex
