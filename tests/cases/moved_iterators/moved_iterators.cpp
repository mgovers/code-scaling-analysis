// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A local iterator or pointer only stands for the container that it starts in if it is proven that it stays there.
// Otherwise a result must not have the name of that container alone. In all of these, `f` and `l` start in `a`, and
// are at the ends of `b` when they are used: the right answer is that for count(b). An algorithm shows the name of the
// iterator instead: count(f) is the number of elements from f. A loop says that its number of iterations is not known.
//
// The iterator is assigned to, by itself, in a loop or in a branch:
// CHECK: ex::end_assigned O(iter@N) incomplete
// CHECK: ex::assigned O(iter@N) incomplete
// CHECK: ex::call_assigned O(iter@N) incomplete
// CHECK: ex::in_branch O(iter@N) incomplete
// CHECK: ex::copied_after_branch O(iter@N) incomplete
// CHECK: ex::in_rows O(count(r)*iter@N) incomplete
// CHECK: ex::in_named_row O(n*iter@N) incomplete
// CHECK: ex::copied_before O(count(g)*log(count(g)))
// CHECK: ex::copied_after O(count(g)*log(count(g)))
// A pointer that is assigned to is still a bound, by its own name.
// CHECK: ex::pointer_assigned O(iter@N) incomplete
// CHECK: ex::call_pointer_assigned O(iter@N) incomplete
// This adds to what it loops over, and moves the end along: what the end is at the start says nothing.
// CHECK: ex::grows_behind_pointer O(iter@N) incomplete
// What is at the iterator has the name of that already.
// CHECK: ex::call_row_at O(count(*row_at::f))
// CHECK: ex::call_row_copied O(count(*row_copied::f))
//
// Something else changes it:
// CHECK: ex::swapped O(count(f)*log(count(f)))
// CHECK: ex::call_swapped O(count(swapped::f)*log(count(swapped::f)))
// CHECK: ex::tied O(count(f)*log(count(f)))
// CHECK: ex::by_reference O(count(f)*log(count(f)))
// CHECK: ex::in_lambda O(count(f)*log(count(f)))
// CHECK: ex::in_generic_lambda O(count(lambda@N::f)*log(count(lambda@N::f)))
// CHECK: ex::captured_by_reference O(count(f)*log(count(f)))
// CHECK: ex::returned_by_lambda O(count(f)*log(count(f)))
// CHECK: ex::exchanged O(count(f)*log(count(f)))
// CHECK: ex::through_pointer O(count(f)*log(count(f)))
// CHECK: ex::through_reference O(count(f)*log(count(f)))
// CHECK: ex::through_cast O(count(f)*log(count(f)))
// CHECK: ex::through_tuple O(count(f)*log(count(f)))
// CHECK: ex::through_nested_tuple O(count(f)*log(count(f)))
// CHECK: ex::through_wrapper O(count(f)*log(count(f))) incomplete
// CHECK: ex::result_assigned O(count(f)*log(count(f)))
// CHECK: ex::result_referenced O(count(f)*log(count(f)))
// CHECK: ex::in_conditional O(count(f)*log(count(f)))
// CHECK: ex::either O(count(f)*log(count(f)))
// CHECK: ex::as_range O(count(f))
// CHECK: ex::other_array O(count(p)*log(count(p)))
// CHECK: ex::other_in_cast O(count(p)*log(count(p)))
// CHECK: ex::other_in_braces O(count(f)*log(count(f)))
// CHECK: ex::other_made O(count(f)*log(count(f)))
// CHECK: ex::other_last O(count(f)*log(count(f)))
// CHECK: ex::other_first O(count(f)*log(count(f)))
// CHECK: ex::other_of_pair O(count(b) + count(f)*log(count(f)))
// CHECK: ex::other_reverse O(count(f)*log(count(f)))
// CHECK: ex::other_address O(count(p)*log(count(p)))
// CHECK: ex::other_address_of_place O(count(p)*log(count(p)))
// CHECK: ex::other_if_true O(count(f)*log(count(f)))
// CHECK: ex::other_object O(count(f)*log(count(f)))
// CHECK: ex::other_pointer O(count(f)*log(count(f)))
// CHECK: ex::kept_by_element O(count(f)*log(count(f)))
// CHECK: ex::other_behind_pointer O(count(f)*log(count(f)))
// CHECK: ex::kept_by_value_of_map O(count(f)*log(count(f)) + log(count(m)))
// CHECK: ex::made_from_number O(count(f))
// CHECK: ex::after_comma O(count(f)*log(count(f)))
// CHECK: ex::given_to_keeper O(count(f)*log(count(f)))
// CHECK: ex::other_member O(count(f)*log(count(f)))
// CHECK: ex::address_in_other O(count(p)*log(count(p)))
// CHECK: ex::address_through_other O(count(p)*log(count(p)))
// CHECK: ex::both_to_other O(count(f)*log(count(f)))
// CHECK: ex::step_of_other O(count(f)*log(count(f)))
// CHECK: ex::through_void O(count(f)*log(count(f)))
// CHECK: ex::pointee_of_other O(count(f)*log(count(f)))
//
// What is known about `g`, which stays in `b`, is of no use for `a`, and the other way around.
// CHECK: ex::known_before O(count(b)*log(count(b)) + count(f)*log(count(f)))
// CHECK: ex::known_after O(count(b)*log(count(b)) + count(f)*log(count(f)))
// CHECK: ex::by_name_of_operator O(count(f)*log(count(f)))
//
// What is assigned looks like it is in `a`: an algorithm that returns where it stopped writing, the same member
// function of another container, and a pointer, also in an object, that leads to another vector.
// CHECK: ex::end_of_copy O(count(f)*log(count(f)))
// CHECK: ex::erased_from_other O(count(f)*log(count(f))) incomplete
// CHECK: ex::other_pointee O(count(f)*log(count(f)))
// CHECK: ex::Cursor::other_pointee O(count(f)*log(count(f)))
// CHECK: ex::end_of_other_copy O(count(f)*log(count(f)))
// What a search looks for can be an iterator as well, and is not where it ends.
// CHECK: ex::found_by_key O(count(f)*log(count(f)) + unknown(std::lower_bound)) incomplete
// CHECK: ex::found_by_key_in_range O(count(f)*log(count(f)) + unknown(std::ranges::upper_bound)) incomplete
//
// A pointer that leaves is not the start of a part of anything either: here the loop runs n + off[i + 1] - off[i]
// times, and not once for each element.
// CHECK: ex::between_offsets O(n*iter@N) incomplete
//
// Gap: an iterator that a generic lambda makes in its captures is not followed. The result is O(count(a)).
// XFAIL: ex::in_capture_of_generic_lambda O(iter@N) incomplete
//
// Gap: what a generic lambda assigns to a variable around it is not followed. The result is O(count(a)*log(count(a))).
// XFAIL: ex::local_of_generic_lambda O(count(f)*log(count(f)))
//
// Gap: the pointer has another name. The result is O(count(p)*log(count(p))), where `p` is first `a`.
// XFAIL: ex::pointer_with_two_names O(count(f)*log(count(f)))
//
// Gap: what follows a part of a text can be reached from it: this counts in all of `text`.
// XFAIL: ex::after_token O(count(text))
//
// A `static` variable keeps the place from the first call, and any function can change a global one.
// CHECK: ex::kept_from_first_call O(count(f)*log(count(f)))
// CHECK: ex::constant_from_first_call O(count(f)*log(count(f)))
// CHECK: ex::global O(count(cursor)*log(count(cursor)))
//
// Controls: these stay in `v`, whatever is done with them.
// CHECK: ex::next O(count(v)*log(count(v))) complete
// CHECK: ex::find O(count(v)) complete
// CHECK: ex::erase O(count(v)*log(count(v))) incomplete
// CHECK: ex::unique O(count(v)*log(count(v))) complete
// CHECK: ex::plus O(count(v)*log(count(v))) complete
// CHECK: ex::steps O(count(v)*log(count(v))) complete
// CHECK: ex::partition O(count(v)*log(count(v))) complete
// CHECK: ex::start_again O(count(v)*log(count(v))) complete
// CHECK: ex::best O(count(v)*log(count(v))) complete
// CHECK: ex::take_turns O(count(v)*log(count(v))) complete
// CHECK: ex::written_after O(count(a) + count(v)*log(count(v))) complete
// CHECK: ex::found_in_range O(count(v)*log(count(v))) incomplete
// CHECK: ex::ring O(count(buf) + n) complete
// CHECK: ex::emptied O(count(v)) complete
// CHECK: ex::emptied_iterator O(count(v)) complete
// CHECK: ex::in_cast O(count(v)) complete
// CHECK: ex::in_braces O(count(v)) complete
// CHECK: ex::end_by_name O(count(v)) complete
// CHECK: ex::last_of_two O(count(v)) complete
// CHECK: ex::from_pair O(count(m) + log(count(m))) complete
// CHECK: ex::from_reverse O(count(v))
// CHECK: ex::by_address O(count(v)) complete
// CHECK: ex::kept_in_tuple O(count(v)*log(count(v)))
// CHECK: ex::kept_in_map O(count(v)*log(count(v)) + log(count(m)))
// CHECK: ex::Named::both_names O(count(r)) complete
// CHECK: ex::not_used O(count(v)*log(count(v))) complete
// CHECK: ex::result_of_step O(count(v)) complete
// CHECK: ex::both_assigned O(count(v)) complete
// CHECK: ex::address_of_element O(count(v)) complete
// CHECK: ex::set_to_null O(count(v)*log(count(v))) complete
// CHECK: ex::with_attribute O(count(v)) complete
// CHECK: ex::same_pointee O(count(*v)*log(count(*v))) complete
// CHECK: ex::other_cast O(count(v)) complete
// CHECK: ex::stepped_for_each O(count(v)*log(count(v))) complete
// CHECK: ex::read_in_generic_lambda O(count(v))
// CHECK: ex::advanced O(count(v)*log(count(v))) complete
// The analysis does not look at all assignments again for each use: that takes minutes here.
// CHECK: ex::many_steps O(count(v)) complete
// Each of these gets its value from the next one.
// CHECK: ex::long_chain O(count(v)) complete
// CHECK: ex::moved_from O(count(v)*log(count(v))) complete
// CHECK: ex::one_of_two O(count(v)*log(count(v))) complete
// CHECK: ex::lookup O(log(count(m)) + count(m)) complete
// CHECK: ex::Table::member O(count(items)*log(count(items))) complete
// CHECK: ex::walk O(count(v)) complete
// CHECK: ex::pointers O(count(v)*log(count(v))) complete
// CHECK: ex::passed_on O(count(v)*log(count(v))) complete
// CHECK: ex::read_by_lambda O(count(v)*log(count(v))) complete
// CHECK: ex::converted O(count(v)*log(count(v))) complete
// CHECK: ex::returned O(count(v)*log(count(v))) complete
// CHECK: ex::in_pair O(count(v)*log(count(v))) complete
// CHECK: ex::in_made_pair O(count(v)*log(count(v))) complete
// CHECK: ex::stored O(count(v)*log(count(v))) complete
// CHECK: ex::constant_global O(count(table)*log(count(table))) complete
// CHECK: ex::each_row O(count(rows) + total(rows)) complete
// An iterator without a container at the start has a name of its own in any case.
// CHECK: ex::each_row_outside O(count(f)*count(rows)) complete
//
// A template that is not instantiated says that not everything is known.
// CHECK: ex::in_template O(count(v)*log(count(v)) + unknown(begin) + unknown(end)) incomplete

#include <algorithm>
#include <cstddef>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace ex {
using Row = std::vector<int>;
using Rows = std::vector<Row>;
using It = Row::iterator;

int end_assigned(Row const &a, Row const &b) {
    int s = 0;
    auto l = a.end();
    l = b.end();
    for (auto it = b.begin(); it != l; ++it) {
        s += *it;
    }
    return s;
}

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

int copied_after_branch(Row &a, Row &b, bool c) {
    auto l = a.end();
    auto f = a.begin();
    if (c) {
        f = b.begin();
        l = b.end();
    }
    int s = 0;
    for (auto i = f; i != l; ++i) {
        s += *i;
    }
    return s;
}

// b can be walked for each row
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
int in_named_row(Rows const &r, Row const &b, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        auto const &a = r[i];
        auto f = a.begin();
        auto l = a.end();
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

// a copy is as good as what it is a copy of
void copied_before(Row &a, Row &b) {
    auto f = a.begin();
    auto g = f;
    g = b.begin();
    std::sort(g, b.end());
}
void copied_after(Row &a, Row &b) {
    auto f = a.begin();
    f = b.begin();
    auto g = f;
    std::sort(g, b.end());
}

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
int call_pointer_assigned(Row const &y, Row const &z) { return pointer_assigned(y, z); }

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
int row_copied(Rows const &a, Rows const &b) {
    auto f = a.begin();
    f = b.begin();
    Row const x = *f;
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_row_copied(Rows const &y, Rows const &z) { return row_copied(y, z); }

void swapped(Row &a, Row &b) {
    auto f = a.begin();
    auto l = a.end();
    auto g = b.begin();
    auto m = b.end();
    std::swap(f, g);
    std::swap(l, m);
    std::sort(f, l);
}
void call_swapped(Row &y, Row &z) { swapped(y, z); }

void tied(Row &a, Row &b) {
    auto f = a.begin();
    auto l = a.end();
    std::tie(f, l) = std::pair(b.begin(), b.end());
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

auto read_in_generic_lambda(Row &v) {
    auto f = v.begin();
    auto at = [&](auto n) { return *(f + n); };
    auto const first = at(1);
    return first + std::count(f, v.end(), 1);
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

void captured_by_reference(Row &a, Row &b) {
    auto f = a.begin();
    auto go = [&g = f, &b] { g = b.begin(); };
    go();
    std::sort(f, b.end());
}

void returned_by_lambda(Row &a, Row &b) {
    auto f = a.begin();
    auto get = [&]() -> It & { return f; };
    get() = b.begin();
    std::sort(f, b.end());
}

void exchanged(Row &a, Row &b) {
    auto f = a.begin();
    auto l = a.end();
    std::exchange(f, b.begin());
    std::exchange(l, b.end());
    std::sort(f, l);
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

void through_nested_tuple(Row &a, Row &b) {
    auto f = a.begin();
    std::tuple<std::tuple<It &>> t(f);
    std::get<0>(std::get<0>(t)) = b.begin();
    std::sort(f, b.end());
}
void through_wrapper(Row &a, Row &b) {
    auto f = a.begin();
    std::pair<std::reference_wrapper<It>, int> p(f, 0);
    p.first.get() = b.begin();
    std::sort(f, b.end());
}

void result_assigned(Row &a, Row &b) {
    auto f = a.begin();
    (++f) = b.begin();
    std::sort(f, b.end());
}
void result_referenced(Row &a, Row &b) {
    auto f = a.begin();
    auto &g = f = a.begin();
    g = b.begin();
    std::sort(f, b.end());
}

void in_conditional(Row &a, Row &b, bool c) {
    auto f = a.begin();
    auto g = b.begin();
    (c ? f : g) = b.begin();
    std::sort(f, b.end());
}

void either(Row &a, Row &b, bool c) {
    auto f = a.begin();
    auto l = a.end();
    f = c ? a.begin() : b.begin();
    l = c ? a.end() : b.end();
    std::sort(f, l);
}

struct Item {
    int value;
};
Item spare[9];
Item *begin(Item *&place) { return place = spare; }
Item *end(Item *&) { return spare + 9; }

int as_range(std::vector<Item> &v) {
    auto f = v.data();
    int s = 0;
    for (auto const &item : f) {
        s += item.value;
    }
    return s + std::count_if(f, spare + 9, [](Item const &item) { return item.value > 0; });
}

void after_comma(Row &a, Row &b, int i) {
    auto f = a.begin();
    (++i, f) = b.begin();
    std::sort(f, b.end());
}

struct Keeper {
    It *kept = nullptr;
    Keeper &operator=(It &place) {
        kept = &place;
        return *this;
    }
};

void given_to_keeper(Row &a, Row &b) {
    auto f = a.begin();
    Keeper keeper;
    keeper = f;
    *keeper.kept = b.begin();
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

void address_through_other(Row &a, Row &b) {
    int *p = a.data();
    auto g = b.begin();
    p = &*g;
    std::sort(p, b.data() + b.size());
}

void both_to_other(Row &a, Row &b) {
    auto f = a.begin();
    auto g = b.begin();
    f = g = b.begin();
    std::sort(f, b.end());
}

void step_of_other(Row &a, Row &b) {
    auto f = a.begin();
    auto g = b.begin();
    f = ++g;
    std::sort(f, b.end());
}

void through_void(Row &a, Row &b) {
    auto f = a.begin();
    auto const &g = f;
    void const *place = &g;
    *(It *)place = b.begin();
    std::sort(f, b.end());
}

void pointee_of_other(Row *a, Row *b) {
    auto f = (*a).begin();
    f = (*b).begin();
    std::sort(f, (*b).end());
}

void known_before(Row &a, Row &b) {
    auto f = a.begin();
    auto g = b.begin();
    std::sort(g, b.end());
    f = g;
    std::sort(f, b.end());
}

void known_after(Row &a, Row &b) {
    auto f = a.begin();
    auto g = b.begin();
    f = g;
    std::sort(f, b.end());
    std::sort(g, b.end());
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

int emptied(Row &v) {
    int *e = v.data() + v.size();
    int s = 0;
    for (int *p = v.data(); p != e; ++p) {
        s += *p;
    }
    e = {};
    e = 0;
    e = NULL;
    return s;
}

int emptied_iterator(Row &v) {
    auto e = v.end();
    int s = 0;
    for (auto i = v.begin(); i != e; ++i) {
        s += *i;
    }
    e = {};
    e = It();
    return s;
}

int in_cast(Row &v) {
    int const *e = v.data();
    e = static_cast<int const *>(v.data() + 2);
    e = (int const *)v.data() + 1;
    int s = 0;
    for (int const *p = v.data(); p != e; ++p) {
        s += *p;
    }
    return s;
}

int in_braces(Row &v) {
    auto e = v.end();
    e = {v.begin() + 3};
    e = It{v.begin() + 2};
    e = It(v.begin() + 1);
    int s = 0;
    for (auto i = v.begin(); i != e; ++i) {
        s += *i;
    }
    return s;
}

int end_by_name(Row &v) {
    auto e = v.begin();
    e = std::end(v);
    e = std::ranges::end(v);
    int s = 0;
    for (auto i = v.begin(); i != e; ++i) {
        s += *i;
    }
    return s;
}

int last_of_two(Row &v) {
    auto e = v.end();
    e = std::max(v.begin(), e - 3);
    int s = 0;
    for (auto i = v.begin(); i != e; ++i) {
        s += *i;
    }
    return s;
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

int from_reverse(Row &v) {
    auto e = v.end();
    e = std::find(v.rbegin(), v.rend(), 3).base();
    int s = 0;
    for (auto i = v.begin(); i != e; ++i) {
        s += *i;
    }
    return s;
}

int by_address(Row &v) {
    int *e = v.data() + v.size();
    e = std::to_address(v.begin() + 1);
    e = std::addressof(v[3]);
    int s = 0;
    for (int *p = v.data(); p != e; ++p) {
        s += *p;
    }
    return s;
}

auto kept_in_tuple(Row &v) {
    auto f = v.begin();
    auto l = v.end();
    std::sort(f, l);
    return std::tuple(f, l, 1);
}

void kept_in_map(Row &v, std::map<std::string, It> &m) {
    auto f = v.begin();
    std::sort(f, v.end());
    m.insert_or_assign("first", f);
}

struct Named {
    Row r;
    int both_names() {
        auto e = r.end();
        e = (*this).r.end();
        int s = 0;
        for (auto i = r.begin(); i != e; ++i) {
            s += *i;
        }
        return s;
    }
};

void other_array(int (&a)[9], int (&b)[9]) {
    int *p = std::begin(a);
    p = b;
    std::sort(p, std::end(b));
}

void other_in_cast(Row const &a, Row &b) {
    auto p = a.data();
    p = static_cast<int const *>(b.data());
    std::sort(const_cast<int *>(p), b.data() + b.size());
}

void other_in_braces(Row &a, Row &b) {
    auto f = a.begin();
    f = {b.begin()};
    std::sort(f, b.end());
}

void other_made(Row &a, Row &b) {
    auto f = a.begin();
    f = It{b.begin()};
    std::sort(f, b.end());
}

void other_last(Row &a, Row &b) {
    auto f = a.begin();
    f = std::max(a.begin(), b.begin());
    std::sort(f, b.end());
}

void other_first(Row &a, Row &b) {
    auto f = a.begin();
    f = std::max(b.begin(), a.begin());
    std::sort(f, b.end());
}

void other_of_pair(Row &a, Row &b) {
    auto f = a.begin();
    f = std::minmax_element(b.begin(), b.end()).first;
    std::sort(f, b.end());
}

void other_reverse(Row &a, Row &b) {
    auto f = a.begin();
    f = b.rend().base();
    std::sort(f, b.end());
}

void other_address(Row &a, Row &b) {
    int *p = a.data();
    p = std::addressof(b[3]);
    std::sort(p, b.data() + b.size());
}

void other_address_of_place(Row &a, Row &b) {
    int *p = a.data();
    p = std::to_address(b.begin());
    std::sort(p, b.data() + b.size());
}

void other_if_true(Row &a, Row &b, bool c) {
    auto f = a.begin();
    f = c ? b.begin() : a.begin();
    std::sort(f, b.end());
}

void other_object(Two &t, Two &u) {
    auto f = t.x.begin();
    f = u.x.begin();
    std::sort(f, u.x.end());
}

void other_pointer(Row **a, Row **b) {
    auto f = (*a)->begin();
    f = (*b)->begin();
    std::sort(f, (*b)->end());
}

struct Holder {
    It &place;
    explicit Holder(It &it) : place(it) {}
};
void kept_by_element(Row &a, Row &b) {
    auto f = a.begin();
    std::vector<Holder> v;
    v.emplace_back(f);
    v[0].place = b.begin();
    std::sort(f, b.end());
}

int numbers[1000];
void other_behind_pointer(Row **a, Row *b) {
    auto f = (*a)->begin();
    *a = b;
    f = (*a)->begin();
    std::sort(f, (*a)->end());
}

void kept_by_value_of_map(Row &a, Row &b) {
    auto f = a.begin();
    std::map<int, Holder> m;
    m.emplace(1, f);
    m.begin()->second.place = b.begin();
    std::sort(f, b.end());
}

struct Numbered {
    int *p;
    explicit Numbered(int *q) : p(q) {}
    Numbered(int i) : p(numbers + i) {}
    int &operator*() const { return *p; }
    Numbered &operator++() {
        ++p;
        return *this;
    }
    Numbered operator++(int) {
        Numbered old = *this;
        ++p;
        return old;
    }
    bool operator==(Numbered const &o) const = default;
    using difference_type = long;
    using value_type = int;
    using pointer = int *;
    using reference = int &;
    using iterator_category = std::forward_iterator_tag;
};
struct Small {
    int d[2];
    Numbered begin() { return Numbered{d}; }
};
auto made_from_number(Small &a) {
    Numbered f = a.begin();
    f = 0;
    return std::count(f, Numbered{1000}, 1);
}

void pointer_with_two_names(Row *a, Row *b) {
    Row *&p = a;
    auto f = p->begin();
    a = b;
    f = p->begin();
    std::sort(f, p->end());
}

void by_name_of_operator(Row &a, Row &b) {
    auto f = a.begin();
    f.operator=(b.begin());
    std::sort(f, b.end());
}

// the elements of a are copied to the start of b
void end_of_copy(Row &a, Row &b) {
    auto f = a.begin();
    f = std::copy(f, a.end(), b.begin());
    std::sort(f, b.end());
}

void erased_from_other(Row &a, Row &b) {
    auto f = a.begin();
    f = b.erase(b.begin());
    std::sort(f, b.end());
}

void other_pointee(Row *a, Row *b) {
    auto f = a->begin();
    auto l = a->end();
    a = b;
    f = a->begin();
    l = a->end();
    std::sort(f, l);
}

struct Cursor {
    Row *row;
    void other_pointee(Row &b) {
        auto f = row->begin();
        auto l = row->end();
        row = &b;
        f = row->begin();
        l = row->end();
        std::sort(f, l);
    }
};

void end_of_other_copy(Row &a, Row &b) {
    auto f = a.begin();
    f = std::remove_copy(f, a.end(), b.begin(), 0);
    std::sort(f, b.end());
}

void found_by_key(Row &a, Row &b) {
    auto f = a.begin();
    f = std::lower_bound(b.begin(), b.end(), f, [](int x, It key) { return x < *key; });
    std::sort(f, b.end());
}
struct ByValue {
    bool operator()(It key, int x) const { return *key < x; }
    bool operator()(int x, It key) const { return x < *key; }
    bool operator()(int x, int y) const { return x < y; }
    bool operator()(It x, It y) const { return *x < *y; }
};
void found_by_key_in_range(Row &a, Row &b) {
    auto f = a.begin();
    f = std::ranges::upper_bound(b, f, ByValue{});
    std::sort(f, b.end());
}

int between_offsets(Row const &d, Row const &off, int n) {
    int s = 0;
    int const *f = d.data();
    auto &g = f;
    for (int i = 0; i < n; ++i) {
        g = d.data();
        int const *p = f + off[i];
        g = d.data() + n;
        for (; p != f + off[i + 1]; ++p) {
            ++s;
        }
    }
    return s;
}

long after_token(std::string_view text, std::string_view token) {
    char const *p = token.data();
    p += token.size();
    return std::count(p, text.data() + text.size(), ',');
}

void constant_from_first_call(Row &a) {
    static auto const f = a.begin();
    static auto const l = a.end();
    std::sort(f, l);
}
void kept_from_first_call(Row &a) {
    static auto f = a.begin();
    static auto l = a.end();
    std::sort(f, l);
}

Row table(1000);
It cursor = table.begin();
void move_cursor(Row &b) { cursor = b.begin(); }
void global(Row &b) { std::sort(cursor, b.end()); }

void next(Row &v) {
    auto it = v.begin();
    it = std::next(it);
    std::sort(it, v.end());
}

int find(Row &v) {
    auto it = v.begin();
    it = std::find(it, v.end(), 1);
    return static_cast<int>(std::count(it, v.end(), 2));
}

void erase(Row &v) {
    auto it = v.begin();
    it = v.erase(it);
    std::sort(it, v.end());
}

void unique(Row &v) {
    auto e = v.end();
    auto b = v.begin();
    std::sort(b, e);
    e = std::unique(b, e);
    std::reverse(b, e);
}

void plus(Row &v) {
    auto it = v.begin();
    it = it + 1;
    std::sort(it, v.end());
}

void steps(Row &v) {
    auto it = v.begin();
    ++it;
    it += 2;
    std::advance(it, 1);
    std::sort(it, v.end());
}

void partition(Row &v) {
    auto b = v.begin();
    b = std::partition(b, v.end(), [](int x) { return x < 0; });
    std::sort(b, v.end());
}

void start_again(Row &v) {
    auto it = v.begin();
    ++it;
    it = v.begin();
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

void written_after(Row const &a, Row &v) {
    auto f = v.begin();
    f = std::copy(a.begin(), a.end(), f);
    std::sort(f, v.end());
}

void found_in_range(Row &v) {
    auto f = v.begin();
    f = std::ranges::find(v, 1);
    f = std::ranges::find(f, v.end(), 2);
    std::sort(f, v.end());
}

void not_used(Row &v) {
    auto f = v.begin();
    (void)f;
    std::sort(f, v.end());
}
int result_of_step(Row &v) {
    auto last = v.end();
    auto e = v.end();
    last = --e;
    int s = 0;
    for (auto i = v.begin(); i != last; ++i) {
        s += *i;
    }
    return s;
}

int both_assigned(Row &v) {
    auto f = v.begin();
    auto g = v.begin();
    f = g = v.end();
    int s = 0;
    for (auto i = v.begin(); i != f; ++i) {
        s += *i;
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

void set_to_null(Row &v) {
    int *p = v.data();
    std::sort(p, p + v.size());
    p = nullptr;
}

int with_attribute(Row &v, bool c) {
    auto e = v.end();
    if (c) [[unlikely]]
        --e;
    int s = 0;
    for (auto i = v.begin(); i != e; ++i) {
        s += *i;
    }
    return s;
}

void same_pointee(Row *v) {
    auto f = (*v).begin();
    f = (*v).begin();
    std::sort(f, (*v).end());
}

int other_cast(Row const &v, void const *key) {
    int s = *(char *)key;
    for (auto i = v.begin(), e = v.end(); i != e; ++i) {
        s += *i;
    }
    return s;
}

void stepped_for_each(Row &v) {
    auto f = v.begin();
    // clang-format off
    for ([[maybe_unused]] int x : v)
        ++f;
    // clang-format on
    std::sort(f, v.end());
}
void advanced(Row &v) {
    auto f = v.begin();
    std::ranges::advance(f, 1);
    std::sort(f, v.end());
}

#define TEN(code) code code code code code code code code code code
int many_steps(Row &v) {
    auto f = v.begin();
    TEN(TEN(TEN(TEN(f = std::next(f); f = std::find(f, v.end(), 1);))))
    return static_cast<int>(f - v.begin());
}
#undef TEN

#define START(x)                                                                                                       \
    auto x##0 = v.begin(), x##1 = x##0, x##2 = x##0, x##3 = x##0, x##4 = x##0, x##5 = x##0, x##6 = x##0, x##7 = x##0,  \
         x##8 = x##0, x##9 = x##0;
#define CHAIN(x)                                                                                                       \
    x##0 = x##1;                                                                                                       \
    x##1 = x##2;                                                                                                       \
    x##2 = x##3;                                                                                                       \
    x##3 = x##4;                                                                                                       \
    x##4 = x##5;                                                                                                       \
    x##5 = x##6;                                                                                                       \
    x##6 = x##7;                                                                                                       \
    x##7 = x##8;                                                                                                       \
    x##8 = x##9;
#define EACH(code) code(x0) code(x1) code(x2) code(x3) code(x4) code(x5) code(x6)
auto long_chain(Row &v) {
    EACH(START)
    EACH(CHAIN)
    x09 = x10;
    x19 = x20;
    x29 = x30;
    x39 = x40;
    x49 = x50;
    x59 = x60;
    return std::count(x00, v.end(), 1);
}
#undef EACH
#undef CHAIN
#undef START

void moved_from(Row &v) {
    auto f = v.begin();
    auto g = v.begin();
    g = std::move(f);
    std::optional<It> kept(f);
    std::sort(g, v.end());
}

void one_of_two(Row &v, bool c) {
    auto f = v.begin();
    f = c ? f + 1 : v.begin();
    std::sort(f, v.end());
}

int lookup(std::map<int, int> const &m, int k) {
    auto it = m.begin();
    it = m.find(k);
    return static_cast<int>(std::count_if(it, m.end(), [](auto const &entry) { return entry.second > 0; }));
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
void member(Table &t) { t.member(); }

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
    std::sort(f, l + copies() - copies() + refers() - names());
}

Row::const_iterator converted(Row &v) {
    auto f = v.begin();
    Row::const_iterator g = f;
    std::sort(f, v.end());
    return g;
}

It returned(Row &v) {
    auto f = v.begin();
    std::sort(f, v.end());
    return f;
}

auto in_pair(Row &v) {
    auto f = v.begin();
    auto l = v.end();
    std::sort(f, l);
    return std::pair(f, l);
}
auto in_made_pair(Row &v) {
    auto f = v.begin();
    auto l = v.end();
    std::sort(f, l);
    return std::make_pair(f, l);
}

void stored(Row &v, std::vector<It> &places) {
    auto f = v.begin();
    places.push_back(f);
    places.emplace_back(f);
    std::sort(f, v.end());
}

int *const first = table.data();
void constant_global() { std::sort(first, first + table.size()); }

void each_row(Rows &rows) {
    for (auto &r : rows) {
        auto f = r.begin();
        f = std::next(f);
        std::reverse(f, r.end());
    }
}
void each_row_outside(Rows &rows) {
    auto f = It{};
    for (auto &r : rows) {
        f = r.begin();
        std::reverse(f, r.end());
    }
}

template <class C> void in_template(C &v) {
    auto f = v.begin();
    auto l = v.end();
    std::sort(f, l);
}
} // namespace ex
