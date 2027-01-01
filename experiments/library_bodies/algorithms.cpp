// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// EXPERIMENT, never merged. Each `RIGHT:` line was worked out by hand before the tool ran on this file.
//
// v: the range; n = count(v). g, w: global. An operation that loops over the element it is at, where each element is
// used once, costs total(v[...].c) in all; where the same element can be used again and again, n*max(v[...].c).
// With -DOWN the same calls go to simple versions written by hand (not for sort), as a control.
#include <algorithm>
#include <cstddef>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

std::vector<int> g;
std::vector<int> w;
inline int sink = 0;

inline int sum(std::vector<int> const &values) {
    int result = 0;
    for (int x : values)
        result += x;
    return result;
}

// A string with slow comparisons of its own, which loop over the FIRST operand. Moving one is constant.
struct Text {
    std::string c;
};
inline bool operator==(Text const &a, Text const &b) {
    int k = 0;
    for (char x : a.c)
        k += x;
    return k == b.c[0];
}
inline bool operator<(Text const &a, Text const &b) {
    int k = 0;
    for (char x : a.c)
        k += x;
    return k < b.c[0];
}

enum class Color { red, green };
inline bool operator==(Color a, Color b) {
    int k = 0;
    for (int x : g)
        k += x;
    return static_cast<int>(a) + k == static_cast<int>(b);
}
inline bool operator<(Color a, Color b) {
    int k = 0;
    for (int x : g)
        k += x;
    return static_cast<int>(a) + k < static_cast<int>(b);
}

// converting it to bool loops over w
struct Truth {
    int b;
    operator bool() const {
        int k = b;
        for (int x : w)
            k += x;
        return k > 0;
    }
};
struct Number {
    int b;
    operator int() const {
        int k = b;
        for (int x : w)
            k += x;
        return k;
    }
};

// its copy and move assignment loop over the member `a` of what they are given
struct Block {
    std::vector<int> a;
    Block() = default;
    Block(Block const &o) : a{} { sink += sum(o.a); }
    Block(Block &&o) noexcept : a{} { sink += sum(o.a); }
    Block &operator=(Block const &o) {
        for (int x : o.a)
            sink += x;
        return *this;
    }
    Block &operator=(Block &&o) noexcept {
        for (int x : o.a)
            sink += x;
        return *this;
    }
};

#ifdef OWN
namespace lib {
template <class I, class T> I find(I first, I last, T const &x) {
    for (; first != last; ++first)
        if (*first == x)
            break;
    return first;
}
template <class I, class P> I find_if(I first, I last, P p) {
    for (; first != last; ++first)
        if (p(*first))
            break;
    return first;
}
template <class I, class P> std::ptrdiff_t count_if(I first, I last, P p) {
    std::ptrdiff_t n = 0;
    for (; first != last; ++first)
        if (p(*first))
            ++n;
    return n;
}
template <class I, class P> bool all_of(I first, I last, P p) {
    for (; first != last; ++first)
        if (!p(*first))
            return false;
    return true;
}
template <class I, class P> P for_each(I first, I last, P p) {
    for (; first != last; ++first)
        p(*first);
    return p;
}
template <class I, class O> O copy(I first, I last, O out) {
    for (; first != last; ++first, ++out)
        *out = *first;
    return out;
}
template <class I, class O> O move(I first, I last, O out) {
    for (; first != last; ++first, ++out)
        *out = std::move(*first);
    return out;
}
template <class I, class O, class F> O transform(I first, I last, O out, F f) {
    for (; first != last; ++first, ++out)
        *out = f(*first);
    return out;
}
template <class I, class T> void fill(I first, I last, T const &x) {
    for (; first != last; ++first)
        *first = x;
}
template <class I, class J> bool equal(I first, I last, J other) {
    for (; first != last; ++first, ++other)
        if (!(*first == *other))
            return false;
    return true;
}
template <class I, class T, class F> T accumulate(I first, I last, T init, F f) {
    for (; first != last; ++first)
        init = f(std::move(init), *first);
    return init;
}
template <class I> I max_element(I first, I last) {
    if (first == last)
        return first;
    I best = first;
    while (++first != last)
        if (*best < *first)
            best = first;
    return best;
}
template <class I, class F> I max_element(I first, I last, F f) {
    if (first == last)
        return first;
    I best = first;
    while (++first != last)
        if (f(*best, *first))
            best = first;
    return best;
}
template <class I, class P> I remove_if(I first, I last, P p) {
    I out = first;
    for (; first != last; ++first)
        if (!p(*first)) {
            *out = std::move(*first);
            ++out;
        }
    return out;
}
template <class I> I unique(I first, I last) {
    if (first == last)
        return last;
    I out = first;
    while (++first != last)
        if (!(*out == *first))
            *++out = std::move(*first);
    return ++out;
}
template <class I, class T> I lower_bound(I first, I last, T const &x) {
    auto n = last - first;
    while (n > 0) {
        auto half = n / 2;
        I middle = first + half;
        if (*middle < x) {
            first = middle + 1;
            n -= half + 1;
        } else {
            n = half;
        }
    }
    return first;
}
} // namespace lib
#else
namespace lib = std;
#endif

using Ints = std::vector<int>;
using Texts = std::vector<Text>;
using Colors = std::vector<Color>;
using Blocks = std::vector<Block>;

// RIGHT: find_int O(count(v))
auto find_int(Ints const &v, int x) { return lib::find(v.begin(), v.end(), x); }
// RIGHT: find_text O(count(v) + total(v[...].c))
auto find_text(Texts const &v, Text const &x) { return lib::find(v.begin(), v.end(), x); }
// RIGHT: find_enum O(count(v)*count(g))
auto find_enum(Colors const &v, Color x) { return lib::find(v.begin(), v.end(), x); }

// RIGHT: find_if_int O(count(v))
auto find_if_int(Ints const &v, int y) {
    return lib::find_if(v.begin(), v.end(), [y](int x) { return x > y; });
}
// RIGHT: find_if_text O(count(v) + total(v[...].c))
auto find_if_text(Texts const &v, Text const &y) {
    return lib::find_if(v.begin(), v.end(), [&y](Text const &x) { return x == y; });
}
// RIGHT: find_if_bool O(count(v)*count(w))
auto find_if_bool(Ints const &v) {
    return lib::find_if(v.begin(), v.end(), [](int x) { return Truth{x}; });
}

// RIGHT: count_if_int O(count(v))
auto count_if_int(Ints const &v, int y) {
    return lib::count_if(v.begin(), v.end(), [y](int x) { return x > y; });
}
// RIGHT: count_if_text O(count(v) + total(v[...].c))
auto count_if_text(Texts const &v, Text const &y) {
    return lib::count_if(v.begin(), v.end(), [&y](Text const &x) { return x == y; });
}
// RIGHT: count_if_default O(count(v)*count(g))
auto count_if_default(Ints const &v) {
    return lib::count_if(v.begin(), v.end(), [](int x, int s = sum(g)) { return x > s; });
}

// RIGHT: all_of_int O(count(v))
auto all_of_int(Ints const &v, int y) {
    return lib::all_of(v.begin(), v.end(), [y](int x) { return x > y; });
}
// RIGHT: all_of_text O(count(v) + total(v[...].c))
auto all_of_text(Texts const &v, Text const &y) {
    return lib::all_of(v.begin(), v.end(), [&y](Text const &x) { return x == y; });
}
// RIGHT: all_of_bool O(count(v)*count(w))
auto all_of_bool(Ints const &v) {
    return lib::all_of(v.begin(), v.end(), [](int x) { return Truth{x}; });
}

// RIGHT: for_each_int O(count(v))
void for_each_int(Ints const &v) {
    lib::for_each(v.begin(), v.end(), [](int x) { sink += x; });
}
// RIGHT: for_each_text O(count(v) + total(v[...].c))
void for_each_text(Texts const &v, Text const &y) {
    lib::for_each(v.begin(), v.end(), [&y](Text const &x) { sink += x == y; });
}
// RIGHT: for_each_default O(count(v)*count(g))
void for_each_default(Ints const &v) {
    lib::for_each(v.begin(), v.end(), [](int x, int s = sum(g)) { sink += x + s; });
}

// RIGHT: copy_int O(count(v))
void copy_int(Ints const &v, Ints &to) { lib::copy(v.begin(), v.end(), to.begin()); }
// Copies the strings in the elements, by the assignment of std::string.
// RIGHT: copy_text O(count(v) + total(v[...].c))
void copy_text(Texts const &v, Texts &to) { lib::copy(v.begin(), v.end(), to.begin()); }
// RIGHT: copy_block O(count(v) + total(v[...].a))
void copy_block(Blocks const &v, Blocks &to) { lib::copy(v.begin(), v.end(), to.begin()); }

// RIGHT: move_int O(count(v))
void move_int(Ints &v, Ints &to) { lib::move(v.begin(), v.end(), to.begin()); }
// Moving a string is constant.
// RIGHT: move_text O(count(v))
void move_text(Texts &v, Texts &to) { lib::move(v.begin(), v.end(), to.begin()); }
// RIGHT: move_block O(count(v) + total(v[...].a))
void move_block(Blocks &v, Blocks &to) { lib::move(v.begin(), v.end(), to.begin()); }

// RIGHT: transform_int O(count(v))
void transform_int(Ints const &v, Ints &to) {
    lib::transform(v.begin(), v.end(), to.begin(), [](int x) { return x + 1; });
}
// RIGHT: transform_text O(count(v) + total(v[...].c))
void transform_text(Texts const &v, Ints &to, Text const &y) {
    lib::transform(v.begin(), v.end(), to.begin(), [&y](Text const &x) { return static_cast<int>(x == y); });
}
// RIGHT: transform_result O(count(v)*count(w))
void transform_result(Ints const &v, Ints &to) {
    lib::transform(v.begin(), v.end(), to.begin(), [](int x) { return Number{x}; });
}

// RIGHT: fill_int O(count(v))
void fill_int(Ints &v, int x) { lib::fill(v.begin(), v.end(), x); }
// Copies the string in x each time, by the assignment of std::string.
// RIGHT: fill_text O(count(v)*count(x.c) + count(v))
void fill_text(Texts &v, Text const &x) { lib::fill(v.begin(), v.end(), x); }
// RIGHT: fill_block O(count(v)*count(x.a) + count(v))
void fill_block(Blocks &v, Block const &x) { lib::fill(v.begin(), v.end(), x); }

// RIGHT: equal_int O(count(v))
bool equal_int(Ints const &v, Ints const &o) { return lib::equal(v.begin(), v.end(), o.begin()); }
// RIGHT: equal_text O(count(v) + total(v[...].c))
bool equal_text(Texts const &v, Texts const &o) { return lib::equal(v.begin(), v.end(), o.begin()); }
// RIGHT: equal_enum O(count(v)*count(g))
bool equal_enum(Colors const &v, Colors const &o) { return lib::equal(v.begin(), v.end(), o.begin()); }

// RIGHT: accumulate_int O(count(v))
int accumulate_int(Ints const &v) {
    return lib::accumulate(v.begin(), v.end(), 0, [](int s, int x) { return s + x; });
}
// RIGHT: accumulate_text O(count(v) + total(v[...].c))
int accumulate_text(Texts const &v, Text const &y) {
    return lib::accumulate(v.begin(), v.end(), 0, [&y](int s, Text const &x) { return s + (x == y); });
}
// RIGHT: accumulate_default O(count(v)*count(g))
int accumulate_default(Ints const &v) {
    return lib::accumulate(v.begin(), v.end(), 0, [](int s, int x, int k = sum(g)) { return s + x + k; });
}

// RIGHT: max_element_int O(count(v))
auto max_element_int(Ints const &v) { return lib::max_element(v.begin(), v.end()); }
// The first operand is the largest one so far, which can be the same each time.
// RIGHT: max_element_text O(count(v)*max(v[...].c) + count(v))
auto max_element_text(Texts const &v) { return lib::max_element(v.begin(), v.end()); }
// RIGHT: max_element_given O(count(v)*max(v[...].c) + count(v))
auto max_element_given(Texts const &v) {
    return lib::max_element(v.begin(), v.end(), [](Text const &a, Text const &b) {
        int k = 0;
        for (char x : a.c)
            k += x;
        return k < b.c[0];
    });
}

// RIGHT: remove_if_int O(count(v))
auto remove_if_int(Ints &v, int y) {
    return lib::remove_if(v.begin(), v.end(), [y](int x) { return x > y; });
}
// RIGHT: remove_if_text O(count(v) + total(v[...].c))
auto remove_if_text(Texts &v, Text const &y) {
    return lib::remove_if(v.begin(), v.end(), [&y](Text const &x) { return x == y; });
}
// The predicate is constant, moving an element is not.
// RIGHT: remove_if_block O(count(v) + total(v[...].a))
auto remove_if_block(Blocks &v) {
    return lib::remove_if(v.begin(), v.end(), [](Block const &x) { return x.a.empty(); });
}

// RIGHT: unique_int O(count(v))
auto unique_int(Ints &v) { return lib::unique(v.begin(), v.end()); }
// The first operand is the last element that is kept, which can be the same each time.
// RIGHT: unique_text O(count(v)*max(v[...].c) + count(v))
auto unique_text(Texts &v) { return lib::unique(v.begin(), v.end()); }
// RIGHT: unique_enum O(count(v)*count(g))
auto unique_enum(Colors &v) { return lib::unique(v.begin(), v.end()); }

// RIGHT: lower_bound_int O(log(count(v)))
auto lower_bound_int(Ints const &v, int x) { return lib::lower_bound(v.begin(), v.end(), x); }
// RIGHT: lower_bound_text O(log(count(v))*max(v[...].c) + log(count(v)))
auto lower_bound_text(Texts const &v, Text const &x) { return lib::lower_bound(v.begin(), v.end(), x); }
// RIGHT: lower_bound_enum O(log(count(v))*count(g))
auto lower_bound_enum(Colors const &v, Color x) { return lib::lower_bound(v.begin(), v.end(), x); }

#ifndef OWN
// RIGHT: sort_int O(count(v)*log(count(v)))
void sort_int(Ints &v) { lib::sort(v.begin(), v.end()); }
// RIGHT: sort_text O(count(v)*log(count(v))*max(v[...].c) + count(v)*log(count(v)))
void sort_text(Texts &v) { lib::sort(v.begin(), v.end()); }
// RIGHT: sort_enum O(count(v)*log(count(v))*count(g))
void sort_enum(Colors &v) { lib::sort(v.begin(), v.end()); }
#endif
