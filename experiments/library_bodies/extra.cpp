// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// EXPERIMENT, never merged. More attempts to get a result that is too low without a sign. Worked out by hand first.
// `A sign` is anything that marks the result besides the iter@N of the main loop.
#include <algorithm>
#include <functional>
#include <numeric>
#include <string>
#include <vector>

std::vector<int> g;
inline int sink = 0;
inline int work() {
    int k = 0;
    for (int x : g)
        k += x;
    return k;
}
enum class Color { red, green };
inline bool operator<(Color a, Color b) { return static_cast<int>(a) + work() < static_cast<int>(b); }
inline bool operator==(Color a, Color b) { return static_cast<int>(a) + work() == static_cast<int>(b); }
inline Color operator+(Color a, Color b) {
    return static_cast<Color>(static_cast<int>(a) + static_cast<int>(b) + work());
}
inline bool operator!(Color a) { return work() == static_cast<int>(a); }
using Colors = std::vector<Color>;
using Ints = std::vector<int>;

// The operator of the enum runs inside std::less.
// RIGHT: max_less O(count(v)*count(g))
auto max_less(Colors const &v) { return std::max_element(v.begin(), v.end(), std::less<>{}); }
// RIGHT: bound_less O(log(count(v))*count(g))
auto bound_less(Colors const &v, Color x) { return std::lower_bound(v.begin(), v.end(), x, std::less<Color>{}); }
// RIGHT: equal_to O(count(v)*count(g))
bool equal_to(Colors const &v, Colors const &o) { return std::equal(v.begin(), v.end(), o.begin(), std::equal_to<>{}); }
// RIGHT: sort_less O(count(v)*log(count(v))*count(g))
void sort_less(Colors &v) { std::sort(v.begin(), v.end(), std::less<>{}); }
// RIGHT: sum_enum O(count(v)*count(g))
Color sum_enum(Colors const &v) { return std::accumulate(v.begin(), v.end(), Color::red); }
// RIGHT: sum_plus O(count(v)*count(g))
Color sum_plus(Colors const &v) { return std::accumulate(v.begin(), v.end(), Color::red, std::plus<>{}); }

// an iterator with slow steps
struct Slow {
    using iterator_category = std::forward_iterator_tag;
    using value_type = int;
    using difference_type = std::ptrdiff_t;
    using pointer = int const *;
    using reference = int const &;
    int const *p;
    int const &operator*() const { return *p; }
    Slow &operator++() {
        sink += work();
        ++p;
        return *this;
    }
    Slow operator++(int) {
        Slow old = *this;
        ++*this;
        return old;
    }
    bool operator==(Slow const &o) const { return p == o.p; }
};
// n: how many steps it is from a to b
// RIGHT: find_slow O(n*count(g))
auto find_slow(Slow a, Slow b) { return std::find(a, b, 3); }
// RIGHT: max_slow O(n*count(g))
auto max_slow(Slow a, Slow b) { return std::max_element(a, b); }
// The steps to the middle and std::distance take n steps in all.
// RIGHT: bound_slow O(n*count(g))
auto bound_slow(Slow a, Slow b) { return std::lower_bound(a, b, 3); }

// a predicate that is slow to copy, which an algorithm does a constant number of times
struct Pred {
    int k = 0;
    Pred() = default;
    Pred(Pred const &o) : k(o.k + work()) {}
    bool operator()(int x) const { return x > k; }
};
// RIGHT: find_pred O(count(v) + count(g))
auto find_pred(Ints const &v, Pred const &p) { return std::find_if(v.begin(), v.end(), p); }

// elements that are slow to destroy; each step of a sort makes one
struct Dies {
    int k = 0;
    Dies() = default;
    Dies(Dies &&o) noexcept : k(o.k) {}
    Dies &operator=(Dies &&o) noexcept {
        k = o.k;
        return *this;
    }
    ~Dies() { sink += work(); }
    bool operator<(Dies const &o) const { return k < o.k; }
};
// RIGHT: sort_dies O(count(v)*log(count(v)) + count(v)*count(g))
void sort_dies(std::vector<Dies> &v) { std::sort(v.begin(), v.end()); }

// fill converts x to an element, each time
struct Made {
    int k = 0;
    Made() = default;
    Made(int x) : k(x + work()) {}
};
// RIGHT: fill_made O(count(v)*count(g))
void fill_made(std::vector<Made> &v, int x) { std::fill(v.begin(), v.end(), x); }
// RIGHT: fill_bytes O(count(v))
void fill_bytes(std::vector<char> &v) { std::fill(v.begin(), v.end(), 'x'); }
// RIGHT: copy_made O(count(v)*count(g))
void copy_made(Ints const &v, std::vector<Made> &to) { std::copy(v.begin(), v.end(), to.begin()); }

// a virtual predicate and a pointer to a function: not known
// RIGHT: find_pointer O(count(v)*unknown(p))
auto find_pointer(Ints const &v, bool (*p)(int)) { return std::find_if(v.begin(), v.end(), p); }
// RIGHT: find_function O(count(v)*unknown(p))
auto find_function(Ints const &v, std::function<bool(int)> const &p) { return std::find_if(v.begin(), v.end(), p); }

// a predicate with a loop over what it captures
// RIGHT: find_captured O(count(v)*count(t))
auto find_captured(Ints const &v, Ints const &t) {
    return std::find_if(v.begin(), v.end(), [&t](int x) {
        for (int y : t)
            if (x == y)
                return true;
        return false;
    });
}
// RIGHT: find_nested O(count(v)*count(t))
auto find_nested(Ints const &v, Ints const &t) {
    return std::count_if(v.begin(), v.end(), [&t](int x) { return std::find(t.begin(), t.end(), x) != t.end(); });
}
// 3 rows, each as long as m: an algorithm in a loop of the user
// RIGHT: rows O(count(m) + total(m[...]))
void rows(std::vector<Ints> &m) {
    for (auto &row : m)
        std::fill(row.begin(), row.end(), 0);
}
// RIGHT: pointers O(n)
auto pointers(int const *p, int n) { return std::find(p, p + n, 3); }
