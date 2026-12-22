// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A sort comes back to each element about log(n) times, so the hinted parts that its comparisons walk do not add up to
// the total: each of the n*log(n) comparisons walks at most the longest row.
//
// OPTION: partitioned=starts
//
// CHECK: ex::sort_by_row O(count(v)*log(count(v))*max(starts[...]))
// CHECK: ex::sort_by_row_inline O(count(v)*log(count(v))*max(starts[...]))
// CHECK: ex::sort_by_row_via_call O(count(v)*log(count(v))*max(starts[...]))
// CHECK: ex::sort_repeatedly O(T*count(v)*log(count(v))*max(starts[...]))
//
// each comparison walks all rows, which do add up to the total
//
// CHECK: ex::sort_by_all_rows O(count(v)*log(count(v))*n + count(v)*log(count(v))*total(starts[...]))
//
// a member function that sorts
//
// CHECK: ex::sort_list O(count(l)*log(count(l)))
// CHECK: ex::sort_list_by_row O(count(l)*log(count(l))*max(starts[...]))
//
// control: an algorithm that passes each element once
//
// CHECK: ex::all_rows O(count(v) + total(starts[...]))

#include <algorithm>
#include <list>
#include <vector>

namespace ex {
int row(std::vector<int> const &starts, int r) {
    int sum = 0;
    for (int k = starts[r]; k < starts[r + 1]; ++k) {
        sum += k;
    }
    return sum;
}

void sort_by_row(std::vector<int> &v, std::vector<int> const &starts) {
    std::sort(v.begin(), v.end(), [&](int a, int b) { return row(starts, a) < row(starts, b); });
}
void sort_by_row_inline(std::vector<int> &v, std::vector<int> const &starts) {
    std::sort(v.begin(), v.end(), [&](int a, int b) {
        int sum = 0;
        for (int k = starts[a]; k < starts[a + 1]; ++k) {
            sum += k;
        }
        return sum < b;
    });
}
void sort_by_row_via_call(std::vector<int> &v, std::vector<int> const &starts) { sort_by_row(v, starts); }
void sort_repeatedly(std::vector<int> &v, std::vector<int> const &starts, int T) {
    for (int t = 0; t < T; ++t) {
        sort_by_row(v, starts);
    }
}

int count_rows(std::vector<int> const &starts, int n) {
    int sum = 0;
    for (int r = 0; r < n; ++r) {
        sum += row(starts, r);
    }
    return sum;
}
void sort_by_all_rows(std::vector<int> &v, std::vector<int> const &starts, int n) {
    std::sort(v.begin(), v.end(), [&](int a, int b) { return a + count_rows(starts, n) < b; });
}

void sort_list(std::list<int> &l) { l.sort(); }
void sort_list_by_row(std::list<int> &l, std::vector<int> const &starts) {
    l.sort([&](int a, int b) { return row(starts, a) < row(starts, b); });
}

int all_rows(std::vector<int> const &v, std::vector<int> const &starts) {
    int sum = 0;
    std::for_each(v.begin(), v.end(), [&](int r) { sum += row(starts, r); });
    return sum;
}
} // namespace ex
