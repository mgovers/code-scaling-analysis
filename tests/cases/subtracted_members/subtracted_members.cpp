// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What is subtracted may only be left out if it is known not to be negative, as far as the function can tell (see also
// tests/cases/subtracted_locals). A minimum can be, wherever it is kept: for the values {-1000, 0}, the loop over the
// bins runs 1001 times, although the maximum is 0.
//
// CHECK: ex::Histogram::build O(count(values) + max_ + min_)
// CHECK: ex::Histogram::build_from_element O(count(values) + max_ + min_)
// CHECK: ex::Histogram::build_with_copy O(count(values) + max_ + min_)
// CHECK: ex::Histogram::build_in_lambda O(count(values) + max_ + min_)
// CHECK: ex::Histogram::build_with_helper O(count(values) + max_ + min_)
// CHECK: ex::Histogram::build_nested O(count(values) + limits_.hi + limits_.lo)
// CHECK: ex::by_reference O(count(values) + r.hi + r.lo)
// CHECK: ex::by_pointer O(count(values) + r->hi + r->lo)
// CHECK: ex::global O(count(values) + g_hi + g_lo)
// CHECK: ex::output_parameter O(count(values) + hi + lo)
//
// The same for a parameter that is changed; what it is then is not known to the caller.
//
// CHECK: ex::negated_parameter O(m + n)
// CHECK: ex::call_negated_parameter O(a + negated_parameter::m)
//
// What a function computes can be anything, and so can an unsigned difference that wraps around.
//
// CHECK: ex::minus_result O(hi + lo + unknown(ex::lowest))
// CHECK: ex::minus_difference_of_sizes O(n + offset)
//
// controls: what the function does not change, what only counts up, sizes, elements and distances
//
// CHECK: ex::Histogram::only_maximum O(count(values) + max_)
// CHECK: ex::Histogram::minus_member O(n)
// CHECK: ex::Histogram::minus_getter O(n)
// CHECK: ex::Histogram::minus_counter O(count(values) + n)
// CHECK: ex::Histogram::minus_other_member O(count(values) + limits_.hi)
// CHECK: ex::unchanged_reference O(r.hi)
// CHECK: ex::unchanged_pointer O(r->hi)
// CHECK: ex::unchanged_global O(n)
// CHECK: ex::counted_parameter O(n)
// CHECK: ex::minus_absolute O(n)
// CHECK: ex::minus_distance O(n)
// CHECK: ex::rows O(n + total(indptr[...]))

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace ex {
int g_lo;
int g_hi;
int g_offset;

struct Limits {
    int lo = 0;
    int hi = 0;
};

int lowest(std::vector<int> const &values);

class Histogram {
  public:
    void build(std::vector<int> const &values) {
        for (int x : values) {
            min_ = std::min(min_, x);
            max_ = std::max(max_, x);
        }
        for (int bin = 0; bin < max_ - min_ + 1; ++bin) {
        }
    }
    void build_from_element(std::vector<int> const &values) {
        min_ = *std::min_element(values.begin(), values.end());
        for (int bin = 0; bin < max_ - min_; ++bin) {
        }
    }
    void build_with_copy(std::vector<int> const &values) {
        for (int x : values)
            min_ = std::min(min_, x);
        int const lo = min_;
        for (int bin = 0; bin < max_ - lo; ++bin) {
        }
    }
    void build_in_lambda(std::vector<int> const &values) {
        std::for_each(values.begin(), values.end(), [this](int x) { min_ = std::min(min_, x); });
        for (int bin = 0; bin < max_ - min_; ++bin) {
        }
    }
    void build_with_helper(std::vector<int> const &values) {
        for (int x : values)
            add(x);
        for (int bin = 0; bin < max_ - min_; ++bin) {
        }
    }
    void build_nested(std::vector<int> const &values) {
        for (int x : values)
            limits_.lo = std::min(limits_.lo, x);
        for (int bin = 0; bin < limits_.hi - limits_.lo; ++bin) {
        }
    }

    void only_maximum(std::vector<int> const &values) {
        for (int x : values)
            max_ = std::max(max_, x);
        for (int bin = 0; bin < max_ - min_; ++bin) {
        }
    }
    void minus_member(int n) const {
        for (int i = 0; i < n - min_; ++i) {
        }
    }
    void minus_getter(int n) const {
        for (int i = 0; i < n - lowest(); ++i) {
        }
    }
    void minus_counter(std::vector<int> const &values, int n) {
        for (int x : values)
            if (x > 3)
                ++found_;
        for (int i = 0; i < n - found_; ++i) {
        }
    }
    void minus_other_member(std::vector<int> const &values) {
        for (int x : values)
            limits_.hi = std::max(limits_.hi, x);
        for (int bin = 0; bin < limits_.hi - limits_.lo; ++bin) {
        }
    }

  private:
    int min_ = 0;
    int max_ = 0;
    int found_ = 0;
    Limits limits_;

    void add(int x) { min_ = std::min(min_, x); }
    int lowest() const { return min_; }
};

void by_reference(Limits &r, std::vector<int> const &values) {
    for (int x : values)
        r.lo = std::min(r.lo, x);
    for (int i = 0; i < r.hi - r.lo; ++i) {
    }
}
void by_pointer(Limits *r, std::vector<int> const &values) {
    for (int x : values)
        r->lo = std::min(r->lo, x);
    for (int i = 0; i < r->hi - r->lo; ++i) {
    }
}
void global(std::vector<int> const &values) {
    for (int x : values)
        g_lo = std::min(g_lo, x);
    for (int i = 0; i < g_hi - g_lo; ++i) {
    }
}
void output_parameter(std::vector<int> const &values, int &lo, int hi) {
    for (int x : values)
        lo = std::min(lo, x);
    for (int i = 0; i < hi - lo; ++i) {
    }
}

void negated_parameter(int n, int m) {
    m = -m;
    for (int i = 0; i < n - m; ++i) {
    }
}
void call_negated_parameter(int a, int b) { negated_parameter(a, b); }

void minus_result(std::vector<int> const &values, int hi) {
    int const lo = lowest(values);
    for (int i = 0; i < hi - lo; ++i) {
    }
}
void minus_difference_of_sizes(std::vector<int> const &a, std::vector<int> const &b, int n) {
    int offset = 0;
    offset += a.size() - b.size();
    for (int i = 0; i < n - offset; ++i) {
    }
}

void unchanged_reference(Limits const &r) {
    for (int i = 0; i < r.hi - r.lo; ++i) {
    }
}
void unchanged_pointer(Limits const *r) {
    for (int i = 0; i < r->hi - r->lo; ++i) {
    }
}
void unchanged_global(int n) {
    for (int i = 0; i < n - g_offset; ++i) {
    }
}
void counted_parameter(int n, int m) {
    ++m;
    for (int i = 0; i < n - m; ++i) {
    }
}
void minus_absolute(int n, int m) {
    for (int i = 0; i < n - std::abs(m); ++i) {
    }
}
void minus_distance(int const *first, int const *last, int n) {
    for (int i = 0; i < n - (last - first); ++i) {
    }
}
// the length of a row is the difference between two elements
void rows(std::vector<int> const &indptr, int n) {
    for (int row = 0; row < n; ++row) {
        for (int i = 0; i < indptr[row + 1] - indptr[row]; ++i) {
        }
    }
}
} // namespace ex
