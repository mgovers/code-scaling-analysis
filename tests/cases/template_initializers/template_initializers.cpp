// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// `T low(x)` is the same as `T low = x`, also in a template that is not instantiated, where it is not known yet what
// the parentheses mean. With more values in them, it is not known what `low` is. All of these are incomplete, like
// everything that depends on template parameters.
//
// They take `high + first` steps, and the first one does not start at 0, but at `-first`.
// CHECK: ex::from_negative O(first + high) incomplete
// CHECK: ex::by_negative O(first + high) incomplete
//
// A constant does not matter.
// CHECK: ex::from_constant O(high) incomplete
// CHECK: ex::by_constant O(high) incomplete
//
// All elements of `items`; what `begin` and `end` do is not known.
// CHECK: ex::iterator O(count(items) + unknown(begin) + unknown(end)) incomplete
//
// `low` can be anything made of the two values, also something negative, so that it counts as well.
// CHECK: ex::by_two_values O(high + low) incomplete
//
// CHECK: ex::by_pack O(high + low) incomplete
//
// The same for where a loop starts: how often it runs is not known.
// CHECK: ex::from_two_values O(iter@N) incomplete
//
// A `Square` is made from one row, but has more elements than that, and a vector that is made from a number has nothing
// to do with the size of a container. A caller only knows that it is the size of `v` there.
// CHECK: ex::call_square O(count(square::v)) incomplete
// CHECK: ex::call_square_assigned O(count(square_assigned::v)) incomplete
// CHECK: ex::call_square_unknown O(count(square_unknown::v)) incomplete
// CHECK: ex::call_filled O(count(filled::v)) incomplete
// CHECK: ex::square_from_pointer O(count(v)) incomplete
// CHECK: ex::unknown_from_pointer O(count(v)) incomplete
// CHECK: ex::call_plain_square O(count(plain_square::v)) complete
//
// Controls: a copy, a reference and a view have the size of the original.
// CHECK: ex::call_copied O(count(u)) incomplete
// CHECK: ex::call_referred O(count(u)) incomplete
// CHECK: ex::call_viewed O(count(u)) complete
//
// `run` calls what it is given m times, and what is in a `std::function` is not known.
// CHECK: ex::job O(m*unknown(ex::run::f)) incomplete
// CHECK: ex::job_of_two_values O(m*unknown(ex::run::f)) incomplete
//
// Controls: the same with `=`.
// CHECK: ex::job_assigned O(m*unknown(ex::run::f)) incomplete
// CHECK: ex::from_negative_assigned O(first + high) incomplete
// CHECK: ex::by_constant_assigned O(high) incomplete
// CHECK: ex::iterator_assigned O(count(items) + unknown(begin) + unknown(end)) incomplete

#include <functional>
#include <span>
#include <vector>

namespace ex {
template <typename T> void from_negative(T first, int high) {
    for (T i(-first); i < high; ++i) {
    }
}
template <typename T> void from_negative_assigned(T first, int high) {
    for (T i = -first; i < high; ++i) {
    }
}
template <typename T> void by_negative(T first, int high) {
    int const low(-first);
    for (int i = 0; i < high - low; ++i) {
    }
}
template <typename T> void from_constant(int high) {
    for (T i(5); i < high; ++i) {
    }
}
template <typename T> void by_constant(int high) {
    T low(5);
    for (T i = 0; i < high - low; ++i) {
    }
}
template <typename T> void by_constant_assigned(int high) {
    T low = 5;
    for (T i = 0; i < high - low; ++i) {
    }
}
template <typename C> void iterator(C const &items) {
    typename C::const_iterator it(items.begin());
    typename C::const_iterator last(items.end());
    for (; it != last; ++it) {
    }
}
template <typename C> void iterator_assigned(C const &items) {
    typename C::const_iterator it = items.begin();
    typename C::const_iterator last = items.end();
    for (; it != last; ++it) {
    }
}
template <typename T> void by_two_values(int a, int b, int high) {
    T low(a, b);
    for (T i = 0; i < high - low; ++i) {
    }
}
template <typename... T> void by_pack(int high, T... values) {
    int low(values...);
    for (int i = 0; i < high - low; ++i) {
    }
}
template <typename T> void from_two_values(int a, int b, int high) {
    for (T i(a, b); i < high; ++i) {
    }
}

template <typename T> struct Square {
    Square(std::vector<T> const &row) : cells(row.size() * row.size()) {}
    explicit Square(T const *row);
    T const *begin() const { return cells.data(); }
    T const *end() const { return cells.data() + cells.size(); }
    std::vector<T> cells;
};
template <typename T> void square(std::vector<T> const &row) {
    Square<T> const v(row);
    for (auto const &x : v) {
    }
}
template <typename T> void call_square(std::vector<T> const &u) { square(u); }
template <typename T> void square_assigned(std::vector<T> const &row) {
    Square<T> const v = row;
    for (auto const &x : v) {
    }
}
template <typename T> void call_square_assigned(std::vector<T> const &u) { square_assigned(u); }
template <typename S, typename T> void square_unknown(std::vector<T> const &row) {
    S const v(row);
    for (auto const &x : v) {
    }
}
template <typename T> void call_square_unknown(std::vector<T> const &u) { square_unknown<Square<T>>(u); }
template <typename T> void filled(int n) {
    std::vector<T> const v(n);
    for (auto const &x : v) {
    }
}
template <typename T> void call_filled(int k) { filled<T>(k); }
template <typename T> void square_from_pointer(std::vector<T> const &row) {
    Square<T> const v(row.data());
    for (auto const &x : v) {
    }
}
template <typename S, typename T> void unknown_from_pointer(std::vector<T> const &row) {
    S const v(row.data());
    for (auto const &x : v) {
    }
}
struct PlainSquare {
    PlainSquare(std::vector<int> const & /* row */) {}
    int const *begin() const { return nullptr; }
    int const *end() const { return nullptr; }
};
void plain_square(std::vector<int> const &row) {
    PlainSquare const v(row);
    for (int const x : v) {
    }
}
void call_plain_square(std::vector<int> const &u) { plain_square(u); }

template <typename T> void copied(std::vector<T> const &items) {
    std::vector<T> const v(items);
    for (auto const &x : v) {
    }
}
template <typename T> void call_copied(std::vector<T> const &u) { copied(u); }
template <typename T> void referred(std::vector<T> const &items) {
    auto const &v(items);
    for (auto const &x : v) {
    }
}
template <typename T> void call_referred(std::vector<T> const &u) { referred(u); }
void viewed(std::vector<int> const &items) {
    std::span<int const> const v(items);
    for (int const x : v) {
    }
}
void call_viewed(std::vector<int> const &u) { viewed(u); }

int run(std::function<int(int)> const &f, int m) {
    int sum = 0;
    for (int i = 0; i < m; ++i) {
        sum += f(i);
    }
    return sum;
}
template <typename T> int job(T base, int m) {
    std::function<int(int)> f([base](int n) { return n; });
    return run(f, m);
}
template <typename T> int job_assigned(T base, int m) {
    std::function<int(int)> f = [base](int n) { return n; };
    return run(f, m);
}
template <typename T> int job_of_two_values(T a, T b, int m) {
    std::function<int(int)> f(a, b);
    return run(f, m);
}
} // namespace ex
