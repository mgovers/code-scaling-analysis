// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The object of `f(n)` and `f[n]` is not a parameter of a static operator: its first parameter is `n`. `work(n)` is
// O(n).
//
// CHECK: ex::by_call O(n) complete
// CHECK: ex::by_subscript O(n) complete
// CHECK: ex::by_lambda O(n) complete
// CHECK: ex::by_variable O(n) complete
// CHECK: ex::second O(m) complete
// CHECK: ex::product O(m*n) complete
// CHECK: ex::none_and_default O(n) complete
// CHECK: ex::in_template O(m) complete
// CHECK: ex::made_by_static O(n) complete
//
// What a function that is called in a loop does with the counter: `i` can go back, so the number of iterations is not
// known. An explicit object is a parameter, so `i` is the second one there.
//
// CHECK: ex::static_goes_back O(iter@N) incomplete
// CHECK: ex::explicit_goes_back O(iter@N) incomplete
// CHECK: ex::member_goes_back O(iter@N) incomplete
// CHECK: ex::static_reads O(n) complete
//
// Which row it gives: another one for each i, or n times the same one
//
// CHECK: ex::static_each_row O(n + total(row(...))) complete
// CHECK: ex::static_same_row O(count(row(...))*n) complete
// CHECK: ex::explicit_each_row O(n + total(rows[...])) complete
// CHECK: ex::free_same_row O(count(first % i)*n) complete
//
// The same row each time as well: `k` is a parameter of the function around the lambda, and not the one for `i`
//
// CHECK: ex::captured_row O(count(row(...))*n) complete
// CHECK: ex::captured_second O(count(row(...))*n) complete
//
// controls: the object is a parameter, or there is no object among the arguments
//
// CHECK: ex::by_member O(n) complete
// CHECK: ex::by_explicit_object O(n) complete
// CHECK: ex::of_explicit_object O(count(items.items)) complete
// CHECK: ex::by_name O(n) complete
// CHECK: ex::by_name_of_object O(n) complete
// CHECK: ex::by_ordinary_lambda O(n) complete
// CHECK: ex::by_free_operator O(count(items)*n) complete

#include <vector>

namespace ex {
int work(int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i)
        sum += i;
    return sum;
}

struct Static {
    static int operator()(int n) { return work(n); }
    static int operator[](int n) { return work(n); }
};
struct Second {
    static int operator()(int, int m) { return work(m); }
};
struct Product {
    static int operator()(int n, int m) {
        int sum = 0;
        for (int i = 0; i < n; ++i)
            sum += work(m);
        return sum;
    }
};
struct Default {
    static int operator()(int n = 3) { return work(n); }
};

int by_call(int n) {
    constexpr Static f{};
    return f(n);
}
int by_subscript(int n) {
    constexpr Static f{};
    return f[n];
}
int by_lambda(int n) {
    constexpr auto f = [](int k) static { return work(k); };
    return f(n);
}
int by_variable(int n) {
    Static f;
    return f(n);
}
int second(int n, int m) { return Second{}(n, m); }
int product(int n, int m) { return Product{}(n, m); }
int none_and_default(int n) { return Default{}() + Default{}(n); }
template <class T> int in_template(T n, int m) { return Second{}(n, m); }
template int in_template(int, int);

struct Maker {
    static auto operator()(int n) {
        return [n] { return work(n); };
    }
};
int made_by_static(int n) { return Maker{}(n)(); }

struct Member {
    int operator()(int n) const { return work(n); }
};
struct Explicit {
    int operator()(this Explicit, int n) { return work(n); }
};
struct Items {
    std::vector<int> items;
    int operator()(this Items const &self, int) {
        int sum = 0;
        for (int item : self.items)
            sum += item;
        return sum;
    }
};
int operator%(std::vector<int> const &items, int n) {
    int sum = 0;
    for (int item : items)
        sum += item + work(n);
    return sum;
}

int by_member(int n) {
    constexpr Member f{};
    return f(n);
}
int by_explicit_object(int n) {
    constexpr Explicit f{};
    return f(n);
}
int of_explicit_object(Items const &items, int n) { return items(n); }
int by_name(int n) { return Static::operator()(n); }
int by_name_of_object(int n) {
    constexpr Static f{};
    return f.operator()(n);
}
int by_ordinary_lambda(int n) {
    constexpr auto f = [](int k) { return work(k); };
    return f(n);
}
int by_free_operator(std::vector<int> const &items, int n) { return items % n; }

struct StaticBack {
    static void operator()(int &i, int k) {
        if (k > 0)
            --i;
    }
};
struct ExplicitBack {
    void operator()(this ExplicitBack, int &i, int k) {
        if (k > 0)
            --i;
    }
};
struct MemberBack {
    void operator()(int &i, int k) const {
        if (k > 0)
            --i;
    }
};
struct StaticRead {
    static int operator()(int &i) { return i; }
};

void static_goes_back(int n, int k) {
    for (int i = 0; i < n; ++i)
        StaticBack{}(i, k);
}
void explicit_goes_back(int n, int k) {
    for (int i = 0; i < n; ++i)
        ExplicitBack{}(i, k);
}
void member_goes_back(int n, int k) {
    for (int i = 0; i < n; ++i)
        MemberBack{}(i, k);
}
int static_reads(int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i)
        sum += StaticRead{}(i);
    return sum;
}

using Row = std::vector<int>;
extern std::vector<Row> const table;
struct StaticRow {
    static Row const &operator()(int i, int) { return table[i]; }
};
struct Rows {
    std::vector<Row> rows;
    Row const &operator[](this Rows const &self, int i) { return self.rows[i]; }
};
enum Place { first };
Row const &operator%(Place place, int) { return table[place]; }

int static_each_row(int n) {
    constexpr StaticRow row{};
    int sum = 0;
    for (int i = 0; i < n; ++i)
        for (int item : row(i, 0))
            sum += item;
    return sum;
}
int static_same_row(int n) {
    constexpr StaticRow row{};
    int sum = 0;
    for (int i = 0; i < n; ++i)
        for (int item : row(0, i))
            sum += item;
    return sum;
}
int explicit_each_row(Rows const &rows, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i)
        for (int item : rows[i])
            sum += item;
    return sum;
}
int free_same_row(int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i)
        for (int item : first % i)
            sum += item;
    return sum;
}
int captured_row(int k, int n) {
    auto row = [&](int) -> Row const & { return table[k]; };
    int sum = 0;
    for (int i = 0; i < n; ++i)
        for (int item : row(i))
            sum += item;
    return sum;
}
int captured_second(int, int k, int n) {
    auto row = [&](this auto const &, int) -> Row const & { return table[k]; };
    int sum = 0;
    for (int i = 0; i < n; ++i)
        for (int item : row(i))
            sum += item;
    return sum;
}
} // namespace ex
