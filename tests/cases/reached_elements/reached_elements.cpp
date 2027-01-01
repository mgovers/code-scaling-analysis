// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// EXPERIMENT, never merged. Where an iterator parameter can get to: the traps for elements_behind_iterators. `cost` goes
// through one element, and the answers were worked out by hand.
//
// Each element once: all parts, whatever the iterator started at and however it is passed on.
//
// CHECK: t_offset O(iter@N + total(a[...].c))
// CHECK: t_next O(iter@N + total(a[...].c))
// CHECK: t_reversed O(iter@N + total(a[...].c))
// CHECK: t_list O(iter@N + total(a[...].c))
// CHECK: t_constant O(iter@N + total(a[...].c))
// CHECK: t_outer O(iter@N + total(a[...].c))
// CHECK: t_own O(iter@N + total(o[...].c))
//
// All of it again and again:
//
// CHECK: t_repeated O(iter@N*n + n*total(a[...].c))
// CHECK: t_in_loop O(iter@N*n + n*total(a[...].c))
// CHECK: t_from_each O(count(a)*iter@N + count(a)*total(a[...].c))
//
// Another one of the rows each time: `r` is the variable of the loop in `t_rows`.
//
// CHECK: t_rows O(count(a)*iter@N + total(r[...].c))
//
// Gap: the same rows, one call further, so there is no loop over them that the analysis knows.
// XFAIL: t_inner O(iter@N*iter@N + total(a[...][...].c))
//
// Not once: it stays, comes back, or an element gets what another one had.
//
// CHECK: t_reset O(iter@N*n + n*total(a[...].c))
// CHECK: t_again O(iter@N*max(a[...].c))
// CHECK: t_shift O(iter@N*max(a[...].c)) incomplete
//
// Another container. `first` and `last` can be of different ones, as long as the loop ends.
//
// CHECK: t_other O(iter@N*max(a[...].c) + iter@N*max(b[...].c))
// CHECK: t_two O(iter@N*max(b[...].c))
// CHECK: t_moved O(iter@N + total(a[...].c) + total(b[...].c))
//
// It is not known where it can be: the name stays one of its own. A base class has other members by the same name.
//
// CHECK: t_linked O(count(linked::p->c)*iter@N)
// CHECK: t_base O(count(once::p->c))
// CHECK: t_view O(count(once_on::p->c))
//
// A large container is put into an element: the largest was not that large at the call, and the result has to say so.
//
// CHECK: t_replaced O(max(a[...].c)) incomplete
// CHECK: t_not_replaced O(max(a[...].c)) complete

#include <iterator>
#include <list>
#include <span>
#include <utility>
#include <vector>

struct Item {
    std::vector<int> c;
};
using V = std::vector<Item>;
int cost(Item const &a) {
    int s = 0;
    for (int const x : a.c)
        s += x;
    return s;
}

template <class I> int walk(I first, I last) {
    int s = 0;
    for (; first != last; ++first)
        s += cost(*first);
    return s;
}
template <class I> int outer(I first, I last) { return walk(first, last); }
template <class I> int repeated(I first, I last, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i)
        s += walk(first, last);
    return s;
}
int t_offset(V &a, int k) { return walk(a.begin() + k, a.end()); }
int t_next(V &a) { return walk(std::next(a.begin()), a.end()); }
int t_reversed(V &a) { return walk(a.rbegin(), a.rend()); }
int t_list(std::list<Item> &a) { return walk(a.begin(), a.end()); }
int t_constant(V &a) { return walk<V::const_iterator>(a.begin(), a.end()); }
int t_outer(V &a) { return outer(a.begin(), a.end()); }
int t_repeated(V &a, int n) { return repeated(a.begin(), a.end(), n); }
struct Own {
    V v;
    auto begin() { return v.begin(); }
    auto end() { return v.end(); }
};
int t_own(Own &o) { return walk(o.begin(), o.end()); }
int t_in_loop(V &a, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i)
        s += walk(a.begin(), a.end());
    return s;
}
int t_from_each(V &a) {
    int s = 0;
    for (auto it = a.begin(); it != a.end(); ++it)
        s += walk(it, a.end());
    return s;
}
int t_rows(std::vector<V> &a) {
    int s = 0;
    for (auto &r : a)
        s += walk(r.begin(), r.end());
    return s;
}
template <class I> int inner(I first, I last) {
    int s = 0;
    for (; first != last; ++first)
        s += walk(first->begin(), first->end());
    return s;
}
int t_inner(std::vector<V> &a) { return inner(a.begin(), a.end()); }

template <class I> int reset(I first, I last, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        I p = first;
        for (; p != last; ++p)
            s += cost(*p);
    }
    return s;
}
int t_reset(V &a, int n) { return reset(a.begin(), a.end(), n); }
template <class I> int again(I first, I last) {
    int s = 0;
    for (; first != last; ++first) {
        s += cost(*first);
        if (s % 7 == 3)
            --first;
    }
    return s;
}
int t_again(V &a) { return again(a.begin(), a.end()); }
template <class I> int shift(I first, I last, I out) {
    int s = 0;
    for (; first != last; ++first, ++out) {
        s += cost(*first);
        *out = *first;
    }
    return s;
}
int t_shift(V &a) { return shift(a.begin(), a.end() - 1, a.begin() + 1); } // the first one is everywhere in the end

template <class I> int other(I first, I last, I o) {
    int s = 0;
    for (; first != last; ++first) {
        s += cost(*first);
        first = o;
    }
    return s;
}
int t_other(V &a, V &b) { return other(a.begin(), a.end(), b.begin()); }
template <class I> int backwards(I first, I last) {
    int s = 0;
    while (first != last) {
        --last;
        s += cost(*last);
    }
    return s;
}
int t_two(V &a, V &b) { return backwards(a.begin(), b.end()); }
int t_moved(V &a, V &b) {
    auto it = a.begin();
    it = b.begin();
    return walk(it, b.end());
}

struct Node {
    std::vector<int> c;
    Node *next;
};
int linked(Node *p) {
    int s = 0;
    for (; p; p = p->next)
        for (int const x : p->c)
            s += x;
    return s;
}
int t_linked(Node *p) { return linked(p); }
struct Base {
    std::vector<int> c;
};
struct Derived : Base {
    std::vector<int> c;
};
int once(Base const *p) {
    ++p;
    --p;
    int s = 0;
    for (int const x : p->c)
        s += x;
    return s;
}
int t_base(std::vector<Derived> const &a) { return once(a.data()); }
int once_on(Item const *p) {
    --p;
    return cost(*p);
}
int t_view(std::span<Item const> s) { return once_on(s.data()); } // it can be before the start of s

int replaced(Item *p, std::vector<int> &large) {
    ++p;
    std::swap(p->c, large);
    return cost(*p);
}
int t_replaced(V &a, std::vector<int> &large) { return replaced(a.data(), large); }
int not_replaced(Item *p) {
    ++p;
    return cost(*p);
}
int t_not_replaced(V &a) { return not_replaced(a.data()); }
