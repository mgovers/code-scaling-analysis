// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Gaps: a local iterator or pointer is taken for the container that it starts in, also if it leaves that. In most of
// these, `f` and `l` start in `a`, and are at the ends of `b` when they are used. The result names `a`, without a sign
// that something is wrong. The right answer has the size of what the iterator leads to at that time, which is `b`.
//
// It is assigned to. The caller then has to see the other argument.
//
// XFAIL: ex::assigned O(count(b))
// XFAIL: ex::call_assigned O(count(z))
// XFAIL: ex::pointer_assigned O(count(b))
//
// It leads to `a` or to `b`, and either can be the larger one. In in_rows, all rows but the first few can walk `b`, and
// the rows themselves are walked at most once.
//
// XFAIL: ex::in_branch O(count(a) + count(b))
// XFAIL: ex::either O(count(a)*log(count(a)) + count(b)*log(count(b)))
// XFAIL: ex::in_rows O(count(b)*count(r) + total(r))
//
// It starts nowhere, and then leads to each row in turn. The result has the name of the iterator,
// count(f) for each row, which says less than the rows do.
//
// XFAIL: ex::each_row_outside O(count(rows) + total(rows))
//
// The value is from another iterator, another member, an address, or another container with the same spelling, as `a`
// itself is assigned to. What an algorithm returns can be where it stopped writing: this copies `a` to `b`.
// For address_in_other, the analysis also has to find that `&b[k]` is in `b`, which it does not do for the first value.
//
// XFAIL: ex::copied_after O(count(b)*log(count(b)))
// XFAIL: ex::known_before O(count(b)*log(count(b)))
// XFAIL: ex::other_member O(count(t.y)*log(count(t.y)))
// XFAIL: ex::address_in_other O(count(b)*log(count(b)))
// XFAIL: ex::other_pointee O(count(b)*log(count(b)))
// XFAIL: ex::end_of_copy O(count(a) + count(b)*log(count(b)))
//
// No other place is assigned here: `token` has to be a part of `text`, and what follows it is counted to the end of
// `text`.
//
// XFAIL: ex::after_token O(count(text))
//
// Something else changes it: a function, a lambda, or another name for it.
//
// XFAIL: ex::swapped O(count(b)*log(count(b)))
// XFAIL: ex::by_reference O(count(b)*log(count(b)))
// XFAIL: ex::in_lambda O(count(b)*log(count(b)))
// XFAIL: ex::in_generic_lambda O(count(b)*log(count(b)))
// XFAIL: ex::local_of_generic_lambda O(count(b)*log(count(b)))
// XFAIL: ex::in_capture_of_generic_lambda O(count(b))
// XFAIL: ex::through_pointer O(count(b)*log(count(b)))
// XFAIL: ex::through_reference O(count(b)*log(count(b)))
// XFAIL: ex::through_cast O(count(b)*log(count(b)))
// XFAIL: ex::through_tuple O(count(b)*log(count(b)))
// XFAIL: ex::result_assigned O(count(b)*log(count(b)))
//
// For these two, the name of the iterator is the best answer: count(f) is the number of elements from `f`. A `static`
// variable keeps the place from the first call, whose argument has no name here, and any function can change a global
// one.
//
// XFAIL: ex::kept_from_first_call O(count(f)*log(count(f)))
// XFAIL: ex::global O(count(cursor)*log(count(cursor)))
//
// Controls, which are right. This adds to what it loops over, and moves the end along. How often depends on the values,
// so no size is an answer.
//
// CHECK: ex::grows_behind_pointer O(iter@N) incomplete
//
// This walks the one row at the iterator, and not all that the iterator can reach.
//
// CHECK: ex::call_row_at O(count(*row_at::f))
//
// These stay in `v`, or in `m`, `items`, `rows` or `buf`, whatever is done with them. count(buf) is 64, so O(n) is
// right for `ring` as well.
//
// CHECK: ex::start_again O(count(v)*log(count(v))) complete
// CHECK: ex::steps O(count(v)*log(count(v))) complete
// CHECK: ex::best O(count(v)*log(count(v))) complete
// CHECK: ex::take_turns O(count(v)*log(count(v))) complete
// CHECK: ex::one_of_two O(count(v)*log(count(v))) complete
// CHECK: ex::find O(count(v)) complete
// CHECK: ex::unique O(count(v)*log(count(v))) complete
// CHECK: ex::written_after O(count(a) + count(v)*log(count(v))) complete
// CHECK: ex::erase O(count(v)*log(count(v)))
// CHECK: ex::from_pair O(count(m) + log(count(m))) complete
// CHECK: ex::address_of_element O(count(v)) complete
// CHECK: ex::ring O(count(buf) + n) complete
// CHECK: ex::set_to_null O(count(v)*log(count(v))) complete
// CHECK: ex::same_pointee O(count(*v)*log(count(*v))) complete
// CHECK: ex::Table::member O(count(items)*log(count(items))) complete
// CHECK: ex::walk O(count(v)) complete
// CHECK: ex::pointers O(count(v)*log(count(v))) complete
// CHECK: ex::each_row O(count(rows) + total(rows)) complete
//
// These are only read or copied.
//
// CHECK: ex::passed_on O(count(v)*log(count(v))) complete
// CHECK: ex::read_by_lambda O(count(v)*log(count(v))) complete
// CHECK: ex::read_in_generic_lambda O(count(v)) complete
// CHECK: ex::in_pair O(count(v)*log(count(v))) complete
// CHECK: ex::stored O(count(v)*log(count(v))) complete
// CHECK: ex::constant_global O(count(table)*log(count(table))) complete
//
// So many assignments must not take minutes.
//
// CHECK: ex::many_steps O(count(v)) complete
//
// A template that is not instantiated says that not everything is known.
//
// CHECK: ex::in_template O(count(v)*log(count(v)) + unknown(begin) + unknown(end)) incomplete
#include <algorithm>
#include <iterator>
#include <map>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace ex {
using Row = std::vector<int>;
using Rows = std::vector<Row>;
using It = Row::iterator;

int assigned(Row const &a, Row const &b) {
    auto f = a.begin();
    auto l = a.end();
    f = b.begin();
    l = b.end();
    int s = 0;
    for (; f != l; ++f) {
        s += *f;
    }
    return s;
}

int call_assigned(Row const &y, Row const &z) { return assigned(y, z); }

int pointer_assigned(Row const &a, Row const &b) {
    int const *p = a.data();
    int const *e = p + a.size();
    p = b.data();
    e = p + b.size();
    int s = 0;
    for (; p != e; ++p) {
        s += *p;
    }
    return s;
}

int in_branch(Row &a, Row &b, bool c) {
    auto f = a.begin();
    auto l = a.end();
    if (c) {
        f = b.begin();
        l = b.end();
    }
    int s = 0;
    for (; f != l; ++f) {
        s += *f;
    }
    return s;
}

void either(Row &a, Row &b, bool c) {
    auto f = a.begin();
    auto l = a.end();
    f = c ? a.begin() : b.begin();
    l = c ? a.end() : b.end();
    std::sort(f, l);
}

int in_rows(Rows const &r, Row const &b) {
    int s = 0;
    for (auto const &a : r) {
        auto l = a.end();
        auto f = a.begin();
        if (s > 3) {
            f = b.begin();
            l = b.end();
        }
        for (; f != l; ++f) {
            s += *f;
        }
    }
    return s;
}

void each_row_outside(Rows &rows) {
    auto f = It{};
    for (auto &r : rows) {
        f = r.begin();
        std::reverse(f, r.end());
    }
}

void copied_after(Row &a, Row &b) {
    auto f = a.begin();
    f = b.begin();
    auto g = f;
    std::sort(g, b.end());
}

void known_before(Row &a, Row &b) {
    auto f = a.begin();
    auto g = b.begin();
    std::sort(g, b.end());
    f = g;
    std::sort(f, b.end());
}

struct Two {
    Row x;
    Row y;
};

void other_member(Two &t) {
    auto f = t.x.begin();
    f = t.y.begin();
    std::sort(f, t.y.end());
}

void address_in_other(Row &a, Row &b, int k) {
    int *p = a.data();
    p = &b[k];
    std::sort(p, b.data() + b.size());
}

void other_pointee(Row *a, Row *b) {
    auto f = a->begin();
    auto l = a->end();
    a = b;
    f = a->begin();
    l = a->end();
    std::sort(f, l);
}

void end_of_copy(Row &a, Row &b) {
    auto f = a.begin();
    f = std::copy(f, a.end(), b.begin());
    std::sort(f, b.end());
}

long after_token(std::string_view text, std::string_view token) {
    char const *p = token.data();
    p += token.size();
    return std::count(p, text.data() + text.size(), ',');
}

void swapped(Row &a, Row &b) {
    auto f = a.begin();
    auto l = a.end();
    auto g = b.begin();
    auto m = b.end();
    std::swap(f, g);
    std::swap(l, m);
    std::sort(f, l);
}

void move_to(It &f, It &l, Row &v) {
    f = v.begin();
    l = v.end();
}

void by_reference(Row &a, Row &b) {
    auto f = a.begin();
    auto l = a.end();
    move_to(f, l, b);
    std::sort(f, l);
}

void in_lambda(Row &a, Row &b) {
    auto f = a.begin();
    auto l = a.end();
    auto next = [&] {
        f = b.begin();
        l = b.end();
    };
    next();
    std::sort(f, l);
}

void in_generic_lambda(Row &a, Row &b) {
    auto go = [](auto &x, auto &y) {
        auto f = x.begin();
        auto l = x.end();
        f = y.begin();
        l = y.end();
        std::sort(f, l);
    };
    go(a, b);
}

void local_of_generic_lambda(Row &a, Row &b) {
    auto f = a.begin();
    auto go = [&](auto &x) {
        auto g = x.begin();
        f = g;
    };
    go(b);
    std::sort(f, b.end());
}

int in_capture_of_generic_lambda(Row &a, Row &b) {
    int s = 0;
    auto go = [l = a.end(), &b, &s](auto x) mutable {
        l = b.end();
        for (auto i = b.begin(); i != l; ++i) {
            s += x;
        }
    };
    go(1);
    return s;
}

void through_pointer(Row &a, Row &b) {
    int *f = a.data();
    int *l = f + a.size();
    int **q = &f;
    *q = b.data();
    q = &l;
    *q = b.data() + b.size();
    std::sort(f, l);
}

void through_reference(Row &a, Row &b) {
    auto f = a.begin();
    auto l = a.end();
    auto &g = f;
    auto &m = l;
    g = b.begin();
    m = b.end();
    std::sort(f, l);
}

void through_cast(Row &a, Row &b) {
    auto f = a.begin();
    auto const &g = f;
    const_cast<It &>(g) = b.begin();
    std::sort(f, b.end());
}

void through_tuple(Row &a, Row &b) {
    auto f = a.begin();
    std::tuple<It &> t(f);
    std::get<0>(t) = b.begin();
    std::sort(f, b.end());
}

void result_assigned(Row &a, Row &b) {
    auto f = a.begin();
    (++f) = b.begin();
    std::sort(f, b.end());
}

void kept_from_first_call(Row &a) {
    static auto f = a.begin();
    static auto l = a.end();
    std::sort(f, l);
}

Row table(1000);
It cursor = table.begin();
It stop = table.end();
void move_cursor(Row &b) {
    cursor = b.begin();
    stop = b.end();
}
void global() { std::sort(cursor, stop); }

void step(int *&place) { ++place; }

int grows_behind_pointer(Row &v) { // with enough capacity
    int n = 0;
    int *e = v.data() + v.size();
    for (int *p = v.data(); p != e; ++p) {
        ++n;
        if (*p > 0) {
            v.push_back(*p - 1);
            step(e);
        }
    }
    return n;
}

int row_at(Rows const &a, Rows const &b) {
    auto f = a.begin();
    f = b.begin();
    Row const &x = *f;
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}

int call_row_at(Rows const &y, Rows const &z) { return row_at(y, z); }

void start_again(Row &v) {
    auto it = v.begin();
    ++it;
    it = v.begin();
    std::sort(it, v.end());
}

void steps(Row &v) {
    auto it = v.begin();
    ++it;
    it += 2;
    std::advance(it, 1);
    std::sort(it, v.end());
}

void best(Row &v) {
    auto most = v.begin();
    for (auto it = v.begin(); it != v.end(); ++it) {
        if (*it > *most) {
            most = it;
        }
    }
    std::sort(most, v.end());
}

// what each of the two starts with is assigned to the other
void take_turns(Row &v) {
    auto f = v.begin();
    auto g = f;
    f = g;
    g = f;
    std::sort(g, v.end());
}

void one_of_two(Row &v, bool c) {
    auto f = v.begin();
    f = c ? f + 1 : v.begin();
    std::sort(f, v.end());
}

int find(Row &v) {
    auto it = v.begin();
    it = std::find(it, v.end(), 1);
    return static_cast<int>(std::count(it, v.end(), 2));
}

void unique(Row &v) {
    auto e = v.end();
    auto b = v.begin();
    std::sort(b, e);
    e = std::unique(b, e);
    std::reverse(b, e);
}

void written_after(Row const &a, Row &v) {
    auto f = v.begin();
    f = std::copy(a.begin(), a.end(), f);
    std::sort(f, v.end());
}

void erase(Row &v) {
    auto it = v.begin();
    it = v.erase(it);
    std::sort(it, v.end());
}

int from_pair(std::map<int, int> &m) {
    auto e = m.end();
    e = m.emplace(3, 4).first;
    e = m.equal_range(3).second;
    int s = 0;
    for (auto i = m.begin(); i != e; ++i) {
        s += i->second;
    }
    return s;
}

int address_of_element(Row &v, int k) {
    int *e = v.data() + v.size();
    e = &v[k];
    int s = 0;
    for (int *p = v.data(); p != e; ++p) {
        s += *p;
    }
    return s;
}

int ring(int const *in, int n) {
    int buf[64]{};
    int *w = std::begin(buf);
    for (int i = 0; i < n; ++i) {
        *w++ = in[i];
        if (w == std::end(buf)) {
            w = buf;
        }
    }
    int s = 0;
    for (int *p = buf; p != w; ++p) {
        s += *p;
    }
    return s;
}

void set_to_null(Row &v) {
    int *p = v.data();
    std::sort(p, p + v.size());
    p = nullptr;
}

void same_pointee(Row *v) {
    auto f = (*v).begin();
    f = (*v).begin();
    std::sort(f, (*v).end());
}

struct Table {
    Row items;
    int at;
    void member() {
        auto f = items.begin();
        f = this->items.begin() + at;
        std::sort(f, items.end());
    }
};

int walk(Row const &v) {
    auto it = v.begin();
    auto const e = v.end();
    int s = 0;
    while (it != e) {
        s += *it++;
    }
    return s;
}

long pointers(Row &v) {
    int *p = v.data();
    int *e = p + v.size();
    p[0] = 1;
    *p = 2;
    std::sort(p, e);
    return e - p;
}

void each_row(Rows &rows) {
    for (auto &r : rows) {
        auto f = r.begin();
        f = std::next(f);
        std::reverse(f, r.end());
    }
}

void take(It, It const &) {}

void passed_on(Row &v) {
    auto f = v.begin();
    auto l = v.end();
    take(f, l);
    take(l, f);
    std::sort(f, l);
}

void read_by_lambda(Row &v) {
    auto f = v.begin();
    auto l = v.end();
    auto copies = [f, l] { return l - f; };
    auto refers = [&] { return *f; };
    auto names = [&f] { return *f; };
    std::sort(f, l + (copies() - copies()) + (refers() - names()));
}

auto read_in_generic_lambda(Row &v) {
    auto f = v.begin();
    auto at = [&](auto n) { return *(f + n); };
    auto const first = at(1);
    return first + std::count(f, v.end(), 1);
}

auto in_pair(Row &v) {
    auto f = v.begin();
    auto l = v.end();
    std::sort(f, l);
    return std::pair(f, l);
}

void stored(Row &v, std::vector<It> &places) {
    auto f = v.begin();
    places.push_back(f);
    places.emplace_back(f);
    std::sort(f, v.end());
}

int *const first = table.data();

void constant_global() { std::sort(first, first + table.size()); }

#define TEN(code) code code code code code code code code code code
int many_steps(Row &v) {
    auto f = v.begin();
    TEN(TEN(TEN(TEN(f = std::next(f); f = std::find(f, v.end(), 1);))))
    return static_cast<int>(f - v.begin());
}
#undef TEN

template <class C> void in_template(C &v) {
    auto f = v.begin();
    auto l = v.end();
    std::sort(f, l);
}
} // namespace ex
