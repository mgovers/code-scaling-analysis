// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What is subtracted may only be left out if nothing in the function suggests that it can be negative. A local variable
// that the function changes can become anything: for values from -1000 to 0, hi - lo is 1000 and hi is 0.
//
// CHECK: ex::counting_sort O(count(v) + hi + lo)
// CHECK: ex::limits O(count(v) + hi + lo)
// CHECK: ex::minmax_iterators O(count(v) + hi + lo)
// CHECK: ex::in_sum O(count(v) + hi + lo)
// CHECK: ex::in_fraction O(count(v) + hi + lo)
// CHECK: ex::as_argument O(count(v) + hi + lo)
// CHECK: ex::through_reference O(count(v) + hi + lo)
// CHECK: ex::in_struct O(count(v) + r.hi + r.lo)
// CHECK: ex::counts_down O(count(v) + hi + level)
//
// Finding the minimum reads all of v, which is not seen yet for an algorithm in std::ranges (gap G3, see
// tests/cases/ranges_algorithms).
//
// XFAIL: ex::minmax O(count(v) + hi + lo)
//
// If the function does not change it, its initializer decides.
//
// CHECK: ex::padded O(n + pad)
// CHECK: ex::call_padded O(a + b)
// CHECK: ex::maybe_padded O(n + pad)
// CHECK: ex::copy_of_lowest O(count(v) + hi + lo)
// CHECK: ex::minus_half O(n)
//
// Something that only counts up from zero is not negative, whatever the kind of loop.
//
// CHECK: ex::triangle O(n^2)
// CHECK: ex::triangle_while O(n^2)
// CHECK: ex::minus_found O(count(v) + n)
// CHECK: ex::minus_total_size O(count(rows) + n)
//
// controls: parameters, constants, sizes and elements
//
// CHECK: ex::minus_parameter O(n)
// CHECK: ex::minus_one O(n)
// CHECK: ex::minus_size O(n)
// CHECK: ex::minus_element O(count(v)*n)

#include <algorithm>
#include <limits>
#include <vector>

namespace ex {
void count_to(int n) {
    for (int i = 0; i < n; ++i) {
    }
}

void counting_sort(std::vector<int> const &v) {
    int lo = 0;
    int hi = 0;
    for (int x : v) {
        lo = std::min(lo, x);
        hi = std::max(hi, x);
    }
    for (int value = 0; value < hi - lo + 1; ++value) {
    }
}
void limits(std::vector<int> const &v) {
    int lo = std::numeric_limits<int>::max();
    int hi = 0;
    for (int x : v) {
        if (x < lo)
            lo = x;
        if (x > hi)
            hi = x;
    }
    for (int i = 0; i < hi - lo; ++i) {
    }
}
void minmax(std::vector<int> const &v) {
    auto [lo, hi] = std::ranges::minmax(v);
    for (int i = 0; i < hi - lo; ++i) {
    }
}
void minmax_iterators(std::vector<int> const &v) {
    auto const [first, last] = std::minmax_element(v.begin(), v.end());
    int const lo = *first;
    int const hi = *last;
    for (int i = 0; i < hi - lo; ++i) {
    }
}
void in_sum(std::vector<int> const &v, int hi) {
    int lo = 0;
    for (int x : v)
        lo = std::min(lo, x);
    for (int i = 0; i < hi - (lo + 1); ++i) {
    }
}
void in_fraction(std::vector<int> const &v, int hi) {
    int lo = 0;
    for (int x : v)
        lo = std::min(lo, x);
    for (int i = 0; i < hi - lo / 2; ++i) {
    }
}
void as_argument(std::vector<int> const &v, int hi) {
    int lo = 0;
    for (int x : v)
        lo = std::min(lo, x);
    count_to(hi - lo);
}
void through_reference(std::vector<int> const &v, int hi) {
    int lo = 0;
    int &lowest = lo;
    for (int x : v)
        lowest = std::min(lowest, x);
    for (int i = 0; i < hi - lo; ++i) {
    }
}
struct Limits {
    int lo = 0;
    int hi = 0;
};
void in_struct(std::vector<int> const &v) {
    Limits r;
    for (int x : v) {
        r.lo = std::min(r.lo, x);
        r.hi = std::max(r.hi, x);
    }
    for (int i = 0; i < r.hi - r.lo; ++i) {
    }
}
void counts_down(std::vector<int> const &v, int hi) {
    int level = 0;
    for (int x : v)
        level -= x;
    for (int i = 0; i < hi - level; ++i) {
    }
}

void padded(int n, int pad) {
    int const first = -pad;
    for (int i = 0; i < n - first; ++i) {
    }
}
void call_padded(int a, int b) { padded(a, b); }
void maybe_padded(int n, int pad, bool is_padded) {
    int const first = is_padded ? -pad : 0;
    for (int i = 0; i < n - first; ++i) {
    }
}
void copy_of_lowest(std::vector<int> const &v, int hi) {
    int lo = 0;
    for (int x : v)
        lo = std::min(lo, x);
    int const first = lo;
    for (int i = 0; i < hi - first; ++i) {
    }
}
void minus_half(int n, int m) {
    int const half = m / 2;
    for (int i = 0; i < n - half; ++i) {
    }
}

void triangle(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n - i; ++j) {
        }
    }
}
void triangle_while(int n) {
    int i = 0;
    while (i < n) {
        for (int j = 0; j < n - i; ++j) {
        }
        ++i;
    }
}
void minus_found(std::vector<int> const &v, int n) {
    int found = 0;
    for (int x : v)
        if (x > 3)
            found++;
    for (int i = 0; i < n - found; ++i) {
    }
}
void minus_total_size(std::vector<std::vector<int>> const &rows, int n) {
    int used = 0;
    for (auto const &row : rows)
        used += row.size();
    for (int i = 0; i < n - used; ++i) {
    }
}

void minus_parameter(int n, int m) {
    for (int i = 0; i < n - m; ++i) {
    }
}
void minus_one(int n) {
    for (int i = 0; i < n - 1; ++i) {
    }
}
void minus_size(std::vector<int> const &v, int n) {
    int const size = static_cast<int>(v.size());
    for (int i = 0; i < n - size; ++i) {
    }
}
void minus_element(std::vector<int> const &v, int n) {
    for (int x : v) {
        for (int i = 0; i < n - x; ++i) {
        }
    }
}
} // namespace ex
