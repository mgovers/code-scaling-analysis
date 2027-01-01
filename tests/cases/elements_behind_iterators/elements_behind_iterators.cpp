// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// EXPERIMENT, never merged. Seven algorithms of the standard library, written by hand, with elements that are numbers,
// a struct with a container, and a nested vector. What a comparison or a move costs is the size of one element; the
// question is what the caller calls that. All answers were worked out by hand before the analysis was changed. The
// number of steps of a loop from `first` to `last` has no name (`iter@N`): that is not a part of this.

#include <utility>
#include <vector>

// every operation goes through its first operand, except for the move, which goes through the one that is moved
struct Item {
    std::vector<int> c;
    Item() = default;
    Item(Item const &) = default;
    Item &operator=(Item const &) = default;
    Item &operator=(Item &&other) {
        for (int &x : other.c)
            x = 0;
        return *this;
    }
};
bool operator==(Item const &a, Item const &b) {
    for (int const x : a.c)
        if (x != b.c.front())
            return false;
    return true;
}
bool operator<(Item const &a, Item const &b) {
    for (int const x : a.c)
        if (x < b.c.front())
            return true;
    return false;
}

using Row = std::vector<int>;
bool same(int a, int b) { return a == b; }
bool same(Item const &a, Item const &b) { return a == b; }
bool same(Row const &a, Row const &b) {
    for (int const x : a)
        if (x != b.front())
            return false;
    return true;
}
bool less(int a, int b) { return a < b; }
bool less(Item const &a, Item const &b) { return a < b; }
bool less(Row const &a, Row const &b) { return !same(a, b); }
void take(int &to, int from) { to = from; }
void take(Item &to, Item &from) { to = std::move(from); }
void take(Row &to, Row &from) {
    for (int const x : from)
        to.front() = x;
}

template <class I, class T> I find(I first, I last, T const &x) {
    for (; first != last; ++first)
        if (same(*first, x))
            return first;
    return last;
}
template <class I, class P> I find_if(I first, I last, P pred) {
    for (; first != last; ++first)
        if (pred(*first))
            return first;
    return last;
}
template <class I, class P> int count_if(I first, I last, P pred) {
    int n = 0;
    for (; first != last; ++first)
        if (pred(*first))
            ++n;
    return n;
}
// `best` stays where it is while the loop goes on: the same element can be compared in every step
template <class I> I max_element(I first, I last) {
    if (first == last)
        return last;
    I best = first;
    while (++first != last)
        if (less(*best, *first))
            best = first;
    return best;
}
template <class I, class T> I lower_bound(I first, I last, T const &x) {
    auto n = last - first;
    while (n > 0) {
        auto const half = n / 2;
        I mid = first + half;
        if (less(*mid, x)) {
            first = mid + 1;
            n -= half + 1;
        } else {
            n = half;
        }
    }
    return first;
}
// `result` stays too, and what is there changes
template <class I> I unique(I first, I last) {
    if (first == last)
        return last;
    I result = first;
    while (++first != last)
        if (!same(*result, *first) && ++result != first)
            take(*result, *first);
    return ++result;
}
template <class I, class O> O move(I first, I last, O out) {
    for (; first != last; ++first, ++out)
        take(*out, *first);
    return out;
}

// Numbers: a step is constant.
//
// CHECK: find_int O(iter@N)
// CHECK: find_if_int O(iter@N)
// CHECK: count_if_int O(iter@N)
// CHECK: max_element_int O(iter@N)
// CHECK: lower_bound_int O(iter@N)
// CHECK: unique_int O(iter@N)
// CHECK: move_int O(iter@N)
//
void find_int(std::vector<int> &v, int s) { ::find(v.begin(), v.end(), s); }
void find_if_int(std::vector<int> &v, int s) {
    ::find_if(v.begin(), v.end(), [&](int x) { return x == s; });
}
void count_if_int(std::vector<int> &v, int s) {
    ::count_if(v.begin(), v.end(), [&](int x) { return x == s; });
}
void max_element_int(std::vector<int> &v) { ::max_element(v.begin(), v.end()); }
void lower_bound_int(std::vector<int> &v, int s) { ::lower_bound(v.begin(), v.end(), s); }
void unique_int(std::vector<int> &v) { ::unique(v.begin(), v.end()); }
void move_int(std::vector<int> &v, std::vector<int> &w) { ::move(v.begin(), v.end(), w.begin()); }

// A struct with a container. `find`, `find_if`, `count_if` and `move` look at each element once: all steps together are
// at most all parts. `best` and `result` can be the longest in every step, and the code of `lower_bound` does not show
// that it is never at the same element twice: there, each step is at most the longest. Gap: `move` is called a product,
// because `take` changes what it moves from, and the loop then has no proof that the sizes add up.
//
// CHECK: find_item O(iter@N + total(v[...].c))
// CHECK: find_if_item O(iter@N + total(v[...].c))
// CHECK: count_if_item O(iter@N + total(v[...].c))
// CHECK: max_element_item O(iter@N*max(v[...].c))
// CHECK: lower_bound_item O(iter@N*max(v[...].c))
// CHECK: unique_item O(iter@N*max(v[...].c))
// XFAIL: move_item O(iter@N + total(v[...].c))
//
void find_item(std::vector<Item> &v, Item const &s) { ::find(v.begin(), v.end(), s); }
void find_if_item(std::vector<Item> &v, Item const &s) {
    ::find_if(v.begin(), v.end(), [&](Item const &i) { return i == s; });
}
void count_if_item(std::vector<Item> &v, Item const &s) {
    ::count_if(v.begin(), v.end(), [&](Item const &i) { return i == s; });
}
void max_element_item(std::vector<Item> &v) { ::max_element(v.begin(), v.end()); }
void lower_bound_item(std::vector<Item> &v, Item const &s) { ::lower_bound(v.begin(), v.end(), s); }
void unique_item(std::vector<Item> &v) { ::unique(v.begin(), v.end()); }
void move_item(std::vector<Item> &v, std::vector<Item> &w) { ::move(v.begin(), v.end(), w.begin()); }

// A nested vector: the same, without a member. `total(v)` is what the analysis calls all rows of `v` together.
//
// CHECK: find_row O(iter@N + total(v))
// CHECK: find_if_row O(iter@N + total(v))
// CHECK: count_if_row O(iter@N + total(v))
// CHECK: max_element_row O(iter@N*max(v))
// CHECK: lower_bound_row O(iter@N*max(v))
// CHECK: unique_row O(iter@N*max(v))
// XFAIL: move_row O(iter@N + total(v))
//
void find_row(std::vector<Row> &v, Row const &s) { ::find(v.begin(), v.end(), s); }
void find_if_row(std::vector<Row> &v, Row const &s) {
    ::find_if(v.begin(), v.end(), [&](Row const &i) { return same(i, s); });
}
void count_if_row(std::vector<Row> &v, Row const &s) {
    ::count_if(v.begin(), v.end(), [&](Row const &i) { return same(i, s); });
}
void max_element_row(std::vector<Row> &v) { ::max_element(v.begin(), v.end()); }
void lower_bound_row(std::vector<Row> &v, Row const &s) { ::lower_bound(v.begin(), v.end(), s); }
void unique_row(std::vector<Row> &v) { ::unique(v.begin(), v.end()); }
void move_row(std::vector<Row> &v, std::vector<Row> &w) { ::move(v.begin(), v.end(), w.begin()); }
