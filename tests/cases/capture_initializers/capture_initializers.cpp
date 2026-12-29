// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A lambda can change a variable through the name that an initializer gives it, as in `[&h = g]`. A size that depends
// on such a variable is not what it was at the start. The rows `p[g]` to `p[g + 1]` only add up to a total if each `g`
// comes once: if the lambda sets it back to 0, the first row is visited each time.
//
// CHECK: ex::view_changed O(count(rv::iota(...))*p[...]) complete
// CHECK: ex::view_changed_by_name O(count(rv::iota(...))*p[...]) complete
// CHECK: ex::offset_changed O(n*p[...]) complete
// CHECK: ex::offset_changed_by_name O(n*p[...]) complete
//
// These start at `-m` or go up to `n`, and not from 0 or up to 2. The size is shown with the variable in the code.
//
// CHECK: ex::start_changed O(lo + n) complete
// CHECK: ex::start_changed_by_name O(lo + n) complete
// CHECK: ex::end_changed O(count(rv::iota(...))) complete
// CHECK: ex::end_changed_by_name O(count(rv::iota(...))) complete
//
// These only change a copy, or nothing, so that the rows add up to a total.
//
// CHECK: ex::copy_changed O(n + total(p[...])) complete
// CHECK: ex::view_copy_changed O(count(rv::iota(...)) + total(p[...])) complete
// CHECK: ex::read_by_name O(n + total(p[...])) complete
// CHECK: ex::Matrix::read_by_this O(n + total(ptr[...])) complete
//
// What a lambda does with a reference or pointer from an initializer is not followed, so that these are too high: each
// only reads the variable, or changes another member. `start_read` begins at 0, and `other_changed` at `first`, which
// is taken as not negative because nothing changes it.
//
// XFAIL: ex::read O(n + total(p[...]))
// XFAIL: ex::view_read O(count(rv::iota(...)) + total(p[...]))
// XFAIL: ex::start_read O(n)
// XFAIL: ex::Matrix::read O(n + total(ptr[...]))
// XFAIL: ex::Matrix::view_transformed O(n + total(views::iota(...) | views::transform(...)))
// XFAIL: ex::Matrix::other_changed O(n)
//
// Here the lambda does change the member that the loop starts from, to `-n`.
//
// CHECK: ex::Matrix::start_changed O(first + n) complete
//
// `this` can also lead to an element of a base class. That is not followed either, although `first` stays the same.
//
// XFAIL: ex::Numbers::element_changed O(n)

#include <ranges>
#include <vector>

namespace ex {
namespace rv = std::views;

int view_changed(std::vector<int> &p, int n) {
    int s = 0;
    for (int g : rv::iota(0, n)) {
        [&h = g] { h = 0; }();
        for (int k = p[g]; k < p[g + 1]; ++k)
            s += k;
    }
    return s;
}

int view_changed_by_name(std::vector<int> &p, int n) {
    int s = 0;
    for (int g : rv::iota(0, n)) {
        [&] { g = 0; }();
        for (int k = p[g]; k < p[g + 1]; ++k)
            s += k;
    }
    return s;
}

int offset_changed(std::vector<int> const &p, int n) {
    int s = 0;
    int b = 0;
    for (int g = 0; g < n; ++g) {
        [&h = b, g] { h = -g; }();
        for (int k = p[g + b]; k < p[g + b + 1]; ++k)
            s += k;
    }
    return s;
}

int offset_changed_by_name(std::vector<int> const &p, int n) {
    int s = 0;
    int b = 0;
    for (int g = 0; g < n; ++g) {
        [&] { b = -g; }();
        for (int k = p[g + b]; k < p[g + b + 1]; ++k)
            s += k;
    }
    return s;
}

int start_changed(int n, int m) {
    int lo = 0;
    int s = 0;
    [&h = lo, m] { h = -m; }();
    for (int i = lo; i < n; ++i)
        ++s;
    return s;
}

int start_changed_by_name(int n, int m) {
    int lo = 0;
    int s = 0;
    [&] { lo = -m; }();
    for (int i = lo; i < n; ++i)
        ++s;
    return s;
}

int end_changed(int n) {
    int s = 0;
    for (int i : rv::iota(0, 3)) {
        [&h = i, n] { h = n; }();
        for (int j : rv::iota(0, i))
            s += j;
    }
    return s;
}

int end_changed_by_name(int n) {
    int s = 0;
    for (int i : rv::iota(0, 3)) {
        [&] { i = n; }();
        for (int j : rv::iota(0, i))
            s += j;
    }
    return s;
}

int copy_changed(std::vector<int> const &p, int n) {
    int s = 0;
    for (int g = 0; g < n; ++g) {
        s += [copy = g]() mutable { return copy = 0; }();
        for (int k = p[g]; k < p[g + 1]; ++k)
            s += k;
    }
    return s;
}

int view_copy_changed(std::vector<int> const &p, int n) {
    int s = 0;
    for (int g : rv::iota(0, n)) {
        s += [copy = g]() mutable { return copy = 0; }();
        for (int k = p[g]; k < p[g + 1]; ++k)
            s += k;
    }
    return s;
}

int read_by_name(std::vector<int> const &p, int n) {
    int s = 0;
    for (int g = 0; g < n; ++g) {
        s += [&] { return g + 1; }();
        for (int k = p[g]; k < p[g + 1]; ++k)
            s += k;
    }
    return s;
}

int read(std::vector<int> const &p, int n) {
    int s = 0;
    for (int g = 0; g < n; ++g) {
        s += [&h = g] { return h + 1; }();
        for (int k = p[g]; k < p[g + 1]; ++k)
            s += k;
    }
    return s;
}

int view_read(std::vector<int> const &p, int n) {
    int s = 0;
    for (int g : rv::iota(0, n)) {
        s += [&h = g] { return h + 1; }();
        for (int k = p[g]; k < p[g + 1]; ++k)
            s += k;
    }
    return s;
}

int start_read(int n) {
    int lo = 0;
    int s = [&h = lo] { return h + 1; }();
    for (int i = lo; i < n; ++i)
        ++s;
    return s;
}

struct Matrix {
    std::vector<int> ptr;
    std::vector<int> hits;
    int first = 0;
    int sum = 0;

    int read_by_this(int n) {
        int s = 0;
        for (int g = 0; g < n; ++g) {
            s += [this](int k) { return ptr[k]; }(g);
            for (int k = ptr[g]; k < ptr[g + 1]; ++k)
                s += k;
        }
        return s;
    }

    int read(int n) {
        int s = 0;
        for (int g = 0; g < n; ++g) {
            s += [self = this](int k) { return self->ptr[k]; }(g);
            for (int k = ptr[g]; k < ptr[g + 1]; ++k)
                s += k;
        }
        return s;
    }

    int view_transformed(int n) {
        int s = 0;
        for (int g = 0; g < n; ++g)
            for (int const x : std::views::iota(ptr[g], ptr[g + 1]) |
                                   std::views::transform([self = this](int k) { return ++self->hits[k]; }))
                s += x;
        return s;
    }

    void other_changed(int n) {
        [self = this] { self->sum = 0; }();
        for (int i = first; i < n; ++i)
            sum += i;
    }

    void start_changed(int n) {
        [self = this, n] { self->first = -n; }();
        for (int i = first; i < n; ++i)
            sum += i;
    }
};

struct Numbers : std::vector<int> {
    int first = 0;

    int element_changed(int n) {
        int s = 0;
        this->front() = 1;
        for (int i = first; i < n; ++i)
            s += i;
        return s;
    }
};

} // namespace ex
