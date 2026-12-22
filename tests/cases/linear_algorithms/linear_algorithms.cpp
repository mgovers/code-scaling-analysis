// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Algorithms that pass over their range once. What is called for each element is inside that loop.
//
// CHECK: ex::both_ends O(count(v))
// CHECK: ex::ordered O(count(v))
// CHECK: ex::without_duplicates O(count(v))
// CHECK: ex::turned O(count(v))
// CHECK: ex::running_total O(count(v))
// CHECK: ex::moved_elements O(count(v))
// CHECK: ex::erased O(count(v))
// CHECK: ex::split_by_work O(count(v)*k)
// CHECK: ex::ordered_rows O(count(rows) + total(rows))
//
// in a template it goes by the name, also for std::ranges
//
// CHECK: ex::largest_of O(count(v))
//
// controls: these do not get a range
//
// CHECK: ex::larger O(1)
// CHECK: ex::largest_of_three O(1)
// CHECK: ex::moved O(1)
// CHECK: ex::own_functions O(1)

#include <algorithm>
#include <numeric>
#include <utility>
#include <vector>

namespace ex {
int both_ends(std::vector<int> const &v) {
    auto const ends = std::minmax_element(v.begin(), v.end());
    return *ends.first + *ends.second;
}
bool ordered(std::vector<int> const &v) { return std::is_sorted(v.begin(), v.end()); }
void without_duplicates(std::vector<int> &v) { (void)std::unique(v.begin(), v.end()); }
void turned(std::vector<int> &v) { std::rotate(v.begin(), v.begin() + 1, v.end()); }
void running_total(std::vector<int> &v) { std::inclusive_scan(v.begin(), v.end(), v.begin()); }
void moved_elements(std::vector<int> &v, std::vector<int> &out) { std::move(v.begin(), v.end(), out.begin()); }
void erased(std::vector<int> &v) { std::erase(v, 3); }
void split_by_work(std::vector<int> &v, int k) {
    (void)std::partition(v.begin(), v.end(), [k](int x) {
        for (int i = 0; i < k; ++i)
            ++x;
        return x > 3;
    });
}
bool ordered_rows(std::vector<std::vector<int>> const &rows) {
    for (auto const &row : rows)
        if (!std::is_sorted(row.begin(), row.end()))
            return false;
    return true;
}

template <class T> auto largest_of(T const &v) { return std::ranges::max(v); }

int larger(int a, int b) { return std::max(a, b); }
int largest_of_three(int a, int b, int c) { return std::max({a, b, c}); }
std::vector<int> moved(std::vector<int> &v) { return std::move(v); }

struct Shape {
    int rotate(int angle) const { return angle; }
    int max(int other) const { return other; }
};
int partition(int n) { return n / 2; }
int own_functions(Shape const &shape, int n) { return shape.rotate(n) + shape.max(n) + partition(n); }
} // namespace ex
