// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A function that is called with fewer arguments than it has parameters evaluates its default arguments in every call.
// If the library calls it, there is no expression for that in the code. `slow` goes through the global `table`, and
// `slow_too` through `other`.
//
// A call in the code has the default argument as an expression. An algorithm that leaves it out costs the same:
//
// CHECK: ex::ordinary O(count(table)*count(v)) complete
// CHECK: ex::for_each_lambda O(count(table)*count(v)) complete
// CHECK: ex::accumulate_lambda O(count(table)*count(v)) complete
// CHECK: ex::named_lambda O(count(table)*count(v)) complete
// CHECK: ex::each_row O(count(table)*total(rows) + count(rows)) complete
//
// a comparator with a third parameter, for each comparison
//
// CHECK: ex::sorts O(count(table)*count(v)*log(count(v))) complete
//
// several default arguments, each of which is evaluated
//
// CHECK: ex::several O(count(table)*count(v) + count(other)*count(v)) complete
//
// One that makes an object with a slow constructor. The size in the cost of a constructor is not worked out, here as
// in the code, so the result has `unknown(...)`.
//
// XFAIL: ex::new_object O(count(table)*count(v))
//
// Function objects: a plain one, one that inherits the operator, one with two of them (for an `int`, the one with the
// slow default argument runs), one from a class template, and a generic lambda.
//
// CHECK: ex::object O(count(table)*count(v)) complete
// CHECK: ex::inherited O(count(table)*count(v)) complete
// CHECK: ex::overloaded O(count(table)*count(v)) complete
// CHECK: ex::class_template O(count(table)*count(v)) complete
// CHECK: ex::generic O(count(table)*count(v)) complete
//
// A constructor can have a default argument too, and still be the one that copies. It runs for each element that is
// passed by value. In the code, a copy has an expression for it.
//
// CHECK: ex::ordinary_copy O(count(table)) complete
// CHECK: ex::passes_copies O(count(table)*count(v)) complete
//
// A default argument that copies a container: the copy is listed and not counted, as in a call in the code. The first
// line is how that shows, and the second one is the right answer.
//
// CHECK: ex::copies_table O(count(v)) incomplete
// XFAIL: ex::copies_table O(count(table)*count(v))
//
// For a `double`, the operator with a default argument runs, which gives the object itself to an algorithm over
// `table`. That is not followed any further, so what it costs there is not known. It is constant: for an `int`, the
// other operator runs. Again, the second line is the right answer.
//
// CHECK: ex::with_itself O(count(table)*count(v)*unknown(ex::Itself::operator())) incomplete
// XFAIL: ex::with_itself O(count(table)*count(v))
//
// controls: default arguments that are constant, such as the size of a parameter, which is not evaluated
//
// CHECK: ex::constant O(count(v)) complete
// CHECK: ex::constant_object O(count(v)) complete
// CHECK: ex::size_of_parameter O(count(v)) complete
//
// A function is given to an algorithm as a pointer. That has no default arguments: the algorithm has to pass all.
//
// CHECK: ex::function_pointer O(count(v)*log(count(v))) complete
//
// `accumulate` passes two arguments, so nothing is left out. The analysis does not know how many it passes, and counts
// the default argument, which is too high. But clang only makes the default argument of an instance of a template if a
// call leaves it out, so for those it is known.
//
// XFAIL: ex::passes_all O(count(v))
// CHECK: ex::passes_all_generic O(count(v)) complete
// CHECK: ex::passes_all_template O(count(v)) complete
//
// The hint says that each call of `next_row` has a row of its own. In one pass over `v`, those add up to all rows at
// most, and that happens `n` times. The default argument costs the same as the same call in the body.
//
// OPTION: partitioned=row_ends
// CHECK: ex::rows_in_body O(count(v)*n + n*total(row_ends[...])) complete
// CHECK: ex::rows_by_default O(count(v)*n + n*total(row_ends[...])) complete
//
// What a default argument changes is not seen, here or in a call in the code: this one makes the loop around it run up
// to `limit`. In the body of the lambda, it is seen.
//
// XFAIL: ex::changes_bound O(count(v)*end + count(v)*limit)
//
// other places where the code has an expression for what is left out: a member, and a constructor that is inherited
//
// CHECK: ex::member_initializer O(count(table)) complete
// CHECK: ex::inherited_constructor O(count(table)) complete

#include <algorithm>
#include <numeric>
#include <vector>

namespace ex {
using Row = std::vector<int>;
Row table;
Row other;
int slow() {
    int sum = 0;
    for (int const x : table) {
        sum += x;
    }
    return sum;
}
int slow_too() {
    int sum = 0;
    for (int const x : other) {
        sum += x;
    }
    return sum;
}

int add(int x, int y = slow()) { return x + y; }
int ordinary(Row const &v) {
    int sum = 0;
    for (int const x : v) {
        sum += add(x);
    }
    return sum;
}
void for_each_lambda(Row &v) {
    std::for_each(v.begin(), v.end(), [](int &x, int y = slow()) { x = y; });
}
int accumulate_lambda(Row const &v) {
    return std::accumulate(v.begin(), v.end(), 0, [](int sum, int x, int y = slow()) { return sum + x * y; });
}
auto named_lambda(Row const &v) {
    auto const is_larger = [](int x, int y = slow()) { return x > y; };
    return std::count_if(v.begin(), v.end(), is_larger);
}
void each_row(std::vector<Row> &rows) {
    for (auto &row : rows) {
        std::for_each(row.begin(), row.end(), [](int &x, int y = slow()) { x = y; });
    }
}
void sorts(Row &v) {
    std::sort(v.begin(), v.end(), [](int a, int b, int y = slow()) { return a * y < b * y; });
}
auto several(Row const &v) {
    return std::count_if(v.begin(), v.end(), [](int x, int y = slow(), int z = slow_too()) { return x > y + z; });
}
struct Made {
    int k;
    Made() : k{slow()} {}
};
auto new_object(Row const &v) {
    return std::count_if(v.begin(), v.end(), [](int x, int y = Made{}.k) { return x > y; });
}

struct Larger {
    bool operator()(int x, int y = slow()) const { return x > y; }
};
struct Inheriting : Larger {};
struct Overloaded {
    bool operator()(int x, int y = slow()) const { return x > y; }
    bool operator()(Row const &x) const { return x.empty(); }
};
template <class T> struct LargerT {
    bool operator()(T x, T y = slow()) const { return x > y; }
};
auto object(Row const &v) { return std::count_if(v.begin(), v.end(), Larger{}); }
auto inherited(Row const &v) { return std::count_if(v.begin(), v.end(), Inheriting{}); }
auto overloaded(Row const &v) { return std::count_if(v.begin(), v.end(), Overloaded{}); }
auto class_template(Row const &v) { return std::count_if(v.begin(), v.end(), LargerT<int>{}); }
auto generic(Row const &v) {
    return std::count_if(v.begin(), v.end(), [](auto x, int y = slow()) { return x > y; });
}

struct Copied {
    int k;
    explicit Copied(int k) : k{k} {}
    Copied(Copied const &from, int y = slow()) : k{from.k + y} {}
};
int get(Copied c) { return c.k; }
int ordinary_copy(Copied const &c) { return get(c); }
auto passes_copies(std::vector<Copied> const &v) {
    return std::count_if(v.begin(), v.end(), [](Copied c) { return c.k > 1; });
}

auto copies_table(Row const &v) {
    return std::count_if(v.begin(), v.end(), [](int x, int y = Row(table).front()) { return x > y; });
}

struct Itself {
    bool operator()(int x) const { return x > 1; }
    bool operator()(double x, long y = std::count_if(table.begin(), table.end(), Itself{})) const { return x > y; }
};
auto with_itself(std::vector<double> const &v) { return std::count_if(v.begin(), v.end(), Itself{}); }

auto constant(Row const &v) {
    return std::count_if(v.begin(), v.end(), [](int x, int y = 1, int z = add(1, 2)) { return x > y + z; });
}
struct LargerThanOne {
    bool operator()(int x, int y = 1) const { return x > y; }
};
auto constant_object(Row const &v) { return std::count_if(v.begin(), v.end(), LargerThanOne{}); }
auto size_of_parameter(Row const &v) {
    return std::count_if(v.begin(), v.end(),
                         [](int x, unsigned long y = sizeof(x)) { return x > static_cast<int>(y); });
}
bool is_less(int a, int b = slow()) { return a < b; }
void function_pointer(Row &v) { std::sort(v.begin(), v.end(), is_less); }

int passes_all(Row const &v) {
    return std::accumulate(v.begin(), v.end(), 0, [](int sum, int x = slow()) { return sum + x; });
}
int passes_all_generic(Row const &v) {
    return std::accumulate(v.begin(), v.end(), 0, [](auto sum, auto x = slow()) { return sum + x; });
}
template <class T> struct Add {
    T operator()(T sum, T x = T{}) const { return sum + x; }
};
int passes_all_template(Row const &v) { return std::accumulate(v.begin(), v.end(), 0, Add<int>{}); }

Row row_ends;
int row = 0;
int next_row() {
    int sum = 0;
    int const r = row++;
    for (int i = row_ends[r]; i < row_ends[r + 1]; ++i) {
        sum += i;
    }
    return sum;
}
void rows_in_body(Row &v, int n) {
    for (int i = 0; i < n; ++i) {
        row = 0;
        std::for_each(v.begin(), v.end(), [](int &x) { x = next_row(); });
    }
}
void rows_by_default(Row &v, int n) {
    for (int i = 0; i < n; ++i) {
        row = 0;
        std::for_each(v.begin(), v.end(), [](int &x, int y = next_row()) { x = y; });
    }
}

int end = 1;
int limit = 1;
void changes_bound(Row &v) {
    for (int i = 0; i < end; ++i) {
        std::for_each(v.begin(), v.end(), [](int &x, int y = (end = limit)) { x = y; });
    }
}

struct Initialized {
    int a;
    int b = slow();
};
int member_initializer() { return Initialized{1}.b; }
struct Base {
    int k;
    explicit Base(int k, int y = slow()) : k{k + y} {}
};
struct Derived : Base {
    using Base::Base;
};
int inherited_constructor() { return Derived(1).k; }
} // namespace ex
