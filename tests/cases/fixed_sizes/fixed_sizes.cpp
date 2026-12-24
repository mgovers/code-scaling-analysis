// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A size that is part of a type, that is written in the code, or that a function always returns, is constant. Only what
// is proven to be: a size that looks like one of those stays as it is.
//
// The number of elements is in the type or in the expression:
//
// CHECK: ex::c_array O(1) complete
// CHECK: ex::standard_array O(1) complete
// CHECK: ex::fixed_span O(1) complete
// CHECK: ex::sorts_array O(1) complete
// CHECK: ex::written_list O(1) complete
// CHECK: ex::gives_list O(1) complete
//
// A function returns the same number each time, also through other functions:
//
// CHECK: ex::walks_all<ex::Matrix<3, 3>> O(1) complete
// CHECK: ex::walks_product<ex::Matrix<3, 3>> O(1) complete
// CHECK: ex::walks_all<ex::Transposed<ex::Matrix<3, 3>, true>> O(1) complete
// CHECK: ex::gives_size O(1) complete
//
// Controls: how much there is to do for each element still counts.
//
// CHECK: ex::array_of_vectors O(total(a)) complete
// CHECK: ex::vectors_in_arrays O(count(rows) + total(row)) complete
// CHECK: ex::vector_of_arrays O(count(rows)) complete
// CHECK: ex::body_per_element O(n) complete
// the comparator goes through v
// CHECK: ex::sorts_with_costly_comparator O(count(v)) complete
// copies the vectors
// CHECK: ex::fills_with_vectors O(1) incomplete
//
// Controls: the number of elements can be different each time.
//
// CHECK: ex::walks_all<ex::Matrix<-1, -1>> O(m.rows(...)*m.cols(...)) complete
// CHECK: ex::walks_all<ex::Matrix<3, -1>> O(m.cols(...)) complete
// CHECK: ex::dynamic_span O(count(s)) complete
// CHECK: ex::not_instantiated O(count(a))
// CHECK: ex::NotInstantiated::walk O(size(...))
// CHECK: ex::changing_member O(count(g)) complete
// CHECK: ex::overridden O(count(s)) complete
// CHECK: ex::replaceable O(replaceable_size(...)) complete
// CHECK: ex::other_at_run_time O(depends(...)) complete
//
// Controls: nothing, or less than nothing, as a bound says how much is below it (as `i < 0` does)
//
// CHECK: ex::up_to_none O(Limits::none(...) + n) complete
// it steps over the bound, and goes on
// CHECK: ex::beyond_fixed O(iter@N) incomplete
//
// Controls: an iterator or pointer into one row of a table can go on into the next ones.
//
// CHECK: ex::clears_table_from_first_row O(count(table[...])) complete
// CHECK: ex::clears_table_by_row_type O(count(first)) complete
// CHECK: ex::sums_rows O(count(table[...])) complete
// CHECK: ex::rotates_table O(count(table[...])) complete
// each call of `next` goes to another row
// CHECK: ex::clears_between_calls O(count(rows.next(...))) complete
// the `end` that is called is not the one of the library
// CHECK: ex::clears_to_own_end O(count(row)) incomplete
//
// Control: the braces of an object are not a list of its elements.
//
// CHECK: ex::gives_steps O(count({...})) complete
//
// Gaps: where an iterator starts, and what a local variable is a copy of, is not followed.
//
// XFAIL: ex::iterates_over_array O(1)
// XFAIL: ex::through_local O(1)

#include <algorithm>
#include <array>
#include <initializer_list>
#include <numeric>
#include <span>
#include <type_traits>
#include <vector>

namespace ex {
void c_array(int (&a)[3]) {
    for (int &x : a) {
        x = 0;
    }
}
void standard_array(std::array<int, 3> &a) {
    for (int &x : a) {
        x = 0;
    }
}
void fixed_span(std::span<int, 3> s) {
    for (int &x : s) {
        x = 0;
    }
}
void sorts_array(std::array<int, 3> &a) { std::sort(a.begin(), a.end()); }
int written_list(int from, int to) {
    int sum = 0;
    for (int const x : {from, to}) {
        sum += x;
    }
    return sum;
}
int sum_of(std::initializer_list<int> values) {
    int sum = 0;
    for (int const x : values) {
        sum += x;
    }
    return sum;
}
int gives_list(int a, int b) { return sum_of({a, b}); }

// a size that is only known at run time is -1
template <int Size> struct Extent {
    static int value() { return Size; }
};
template <> struct Extent<-1> {
    int size;
    int value() const { return size; }
};
template <int Rows, int Cols> class Matrix {
  public:
    int rows() const { return rows_.value(); }
    int cols() const { return cols_.value(); }
    int size() const { return rows() * cols(); }

  private:
    Extent<Rows> rows_;
    Extent<Cols> cols_;
};
template <class M, bool Swap> class Transposed {
  public:
    explicit Transposed(M const &m) : m_(m) {}
    long rows() const { return Swap ? m_.cols() : m_.rows(); }
    long cols() const { return static_cast<long>(Swap ? m_.rows() : m_.cols()); }

  private:
    M const &m_;
};
template <class M> int walks_all(M const &m) {
    int sum = 0;
    for (int i = 0; i < m.rows(); ++i) {
        for (int j = 0; j < m.cols(); ++j) {
            sum += i * j;
        }
    }
    return sum;
}
template <class M> int walks_product(M const &m) {
    int sum = 0;
    for (int i = 0; i < m.size(); ++i) {
        sum += i;
    }
    return sum;
}
int uses(Matrix<3, 3> const &a, Matrix<-1, -1> const &b, Matrix<3, -1> const &c) {
    return walks_all(a) + walks_product(a) + walks_all(Transposed<Matrix<3, 3>, true>{a}) + walks_all(b) + walks_all(c);
}
int count_to(int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        sum += i;
    }
    return sum;
}
int gives_size(Matrix<3, 3> const &m) { return count_to(m.rows()); }

int array_of_vectors(std::array<std::vector<int>, 3> const &a) {
    int sum = 0;
    for (auto const &v : a) {
        for (int const x : v) {
            sum += x;
        }
    }
    return sum;
}
int vectors_in_arrays(std::vector<std::array<std::vector<int>, 3>> const &rows) {
    int sum = 0;
    for (auto const &row : rows) {
        for (auto const &v : row) {
            for (int const x : v) {
                sum += x;
            }
        }
    }
    return sum;
}
int vector_of_arrays(std::vector<std::array<int, 3>> const &rows) {
    int sum = 0;
    for (auto const &row : rows) {
        for (int const x : row) {
            sum += x;
        }
    }
    return sum;
}
void body_per_element(std::array<int, 3> &a, int n) {
    for (int &x : a) {
        x = count_to(n);
    }
}
void sorts_with_costly_comparator(std::array<int, 3> &a, std::vector<int> const &v) {
    std::sort(a.begin(), a.end(), [&](int x, int y) {
        for (int const z : v) {
            x += z;
        }
        return x < y;
    });
}
void fills_with_vectors(std::array<std::vector<int>, 3> &a, std::vector<int> const &v) { a.fill(v); }

void dynamic_span(std::span<int> s) {
    for (int &x : s) {
        x = 0;
    }
}
template <class T, int N> void not_instantiated(std::array<T, N> &a) {
    for (auto &x : a) {
        x = 0;
    }
}
template <class T> struct NotInstantiated {
    int size() const { return 3; }
    void walk() const {
        for (int i = 0; i < size(); ++i) {
        }
    }
};
struct Growing {
    int size_ = 3;
    int size() const { return size_; }
};
void changing_member(Growing const &g) {
    for (int i = 0; i < g.size(); ++i) {
    }
}
struct Shape {
    virtual ~Shape() = default;
    virtual int size() const { return 3; }
};
struct Polygon : Shape {
    int corners = 0;
    int size() const override { return corners; }
};
void overridden(Shape const &s) {
    for (int i = 0; i < s.size(); ++i) {
    }
}
[[gnu::weak]] int replaceable_size() { return 3; }
void replaceable() {
    for (int i = 0; i < replaceable_size(); ++i) {
    }
}
int run_time_size;
int depends() { return std::is_constant_evaluated() ? 3 : run_time_size; }
void other_at_run_time() {
    for (int i = 0; i < depends(); ++i) {
    }
}

struct Limits {
    static int none() { return 0; }
    static unsigned two() { return 2; }
};
void up_to_none(int n) {
    for (int i = -n; i < Limits::none(); ++i) {
    }
}
void beyond_fixed() {
    for (unsigned i = 3; i != Limits::two(); ++i) {
    }
}

void clears_table_from_first_row(std::array<int, 3> *table, int n) {
    std::fill(table[0].data(), table[0].data() + 3 * n, 0);
}
int sums_rows(std::array<int, 3> const *table, int from, int to) {
    return std::accumulate(table[from].begin(), table[to].end(), 0);
}
void rotates_table(std::array<int, 3> *table, int n) {
    std::rotate(table[0].begin(), table[0].end(), table[n].begin());
}
void clear_from(std::array<int, 3> &first, int n) { std::fill(first.data(), first.data() + 3 * n, 0); }
void clears_table_by_row_type(std::array<int, 3> &first, int n) { clear_from(first, n); }
struct Rows {
    std::array<int, 3> *at;
    int step;
    std::array<int, 3> &next() { return *(at += step); }
};
void clears_between_calls(Rows &rows) { std::fill(rows.next().begin(), rows.next().end(), 0); }
struct Cell {
    int rows_below;
};
Cell *begin(std::array<Cell, 3> &row) { return row.data(); }
Cell *end(std::array<Cell, 3> &row) { return row.data() + 3 * row[0].rows_below; }
void clears_to_own_end(std::array<Cell, 3> &row) { std::fill(begin(row), end(row), Cell{}); }

struct Steps {
    int from;
    int to;
    struct Iterator {
        int at;
        int operator*() const { return at; }
        Iterator &operator++() {
            ++at;
            return *this;
        }
        bool operator!=(Iterator const &other) const { return at != other.at; }
    };
    Iterator begin() const { return {from}; }
    Iterator end() const { return {to}; }
};
int sum_of_steps(Steps steps) {
    int sum = 0;
    for (int const x : steps) {
        sum += x;
    }
    return sum;
}
void iterates_over_array(std::array<int, 3> &a) {
    for (auto it = a.begin(); it != a.end(); ++it) {
        *it = 0;
    }
}
void through_local(Matrix<3, 3> const &m) {
    int const rows = m.rows();
    for (int i = 0; i < rows; ++i) {
    }
}
int gives_steps(int n) { return sum_of_steps({0, n}); }
} // namespace ex
