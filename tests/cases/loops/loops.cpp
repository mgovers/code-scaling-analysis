// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// CHECK: (anonymous namespace)::first O(1)
// CHECK: (anonymous namespace)::scale O(count(values))
// CHECK: (anonymous namespace)::dot_all_pairs O(count(a)*count(b))
// CHECK: (anonymous namespace)::sum O(count(values)) complete
// CHECK: (anonymous namespace)::mixed O(count(a)^2) complete
// CHECK: (anonymous namespace)::sort_values O(count(values)*log(count(values)))
// CHECK: (anonymous namespace)::contains_after_first O(count(v))
// CHECK: (anonymous namespace)::Block::scale_all O(1)
// CHECK: (anonymous namespace)::scale_fixed O(1)
// CHECK: (anonymous namespace)::matmul O(n^3)
// `do {...} while (false)` runs once: what is in it counts, but it is not a loop
// CHECK: (anonymous namespace)::once O(1) complete
// CHECK: (anonymous namespace)::loop_that_runs_once O(count(v)) complete
// CHECK: (anonymous namespace)::macro_like O(1) complete
// what the condition does still counts, once, although its value is known
// CHECK: (anonymous namespace)::comma_in_condition O(count(v)^2) complete
// CHECK: (anonymous namespace)::call_in_condition O(count(v)^2) complete
// CHECK: (anonymous namespace)::assignment_in_condition O(count(v)^2) complete
// CHECK: (anonymous namespace)::unknown_in_condition O(unknown(declared)) incomplete
// control: this one can run any number of times
// CHECK: (anonymous namespace)::until_found O(iter@N) incomplete
//
#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace {
// constant
constexpr auto first(std::span<int32_t const> values) { return values[0]; }

// linear: count(values)
void scale(std::span<double> values, double factor) {
    for (auto &v : values) {
        v *= factor;
    }
}

// quadratic: count(a) * count(b)
double dot_all_pairs(std::span<double const> a, std::span<double const> b) {
    double sum = 0.0;
    for (auto x : a) {
        for (auto y : b) {
            sum += x * y;
        }
    }
    return sum;
}

// linear: count(values)
double sum(std::span<double const> values) {
    double result = 0.0;
    for (auto v : values) {
        result += v;
    }
    return result;
}

// linear + quadratic: dominated by the quadratic term
double mixed(std::span<double const> a) { return sum(a) + dot_all_pairs(a, a); }

// n log n
void sort_values(std::vector<int> &values) { std::sort(values.begin(), values.end()); }

// an iterator pair is named after its container, not after the iterator variables
bool contains_after_first(std::vector<int> const &v, int x) {
    auto const first = v.begin() + 1;
    auto const last = v.end();
    return std::find(first, last, x) != last;
}

// compile-time constants (template parameters, constexpr members) do not scale with the input
template <int N> struct Block {
    static constexpr int size = N;
    void scale_all(double *v) {
        for (int i = 0; i < size; ++i) {
            v[i] *= 2.0;
        }
    }
};

template <int N> void scale_fixed(double *v) {
    for (int i = 0; i < N; ++i) {
        v[i] *= 2.0;
    }
}

// classic index loop: cubic
void matmul(double *c, double const *a, double const *b, int n) {
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            for (int k = 0; k < n; ++k)
                c[i * n + j] += a[i * n + k] * b[k * n + j];
}

int once(int x) {
    do {
        if (x < 0) {
            break;
        }
        ++x;
    } while (false);
    return x;
}

int loop_that_runs_once(std::vector<int> const &v) {
    int sum = 0;
    do {
        for (int const x : v) {
            sum += x;
        }
    } while (false);
    return sum;
}

int macro_like(int x) {
    do {
        ++x;
    } while (0);
    return x;
}

int heavy(std::vector<int> const &v) {
    int sum = 0;
    for (int const x : v) {
        for (int const y : v) {
            sum += x * y;
        }
    }
    return sum;
}

int comma_in_condition(std::vector<int> const &v) {
    int runs = 0;
    do {
        ++runs;
    } while (heavy(v), false);
    return runs;
}

int call_in_condition(std::vector<int> const &v) {
    int runs = 0;
    do {
        ++runs;
    } while (heavy(v) > 0 && false);
    return runs;
}

int assignment_in_condition(std::vector<int> const &v) {
    int sum = 0;
    do {
        ++sum;
    } while ((sum = heavy(v), 0));
    return sum;
}

bool declared(int x);
int unknown_in_condition(int x) {
    do {
        ++x;
    } while (declared(x) && false);
    return x;
}

int until_found(int const *p) {
    do {
        ++p;
    } while (*p != 0);
    return *p;
}
} // namespace
