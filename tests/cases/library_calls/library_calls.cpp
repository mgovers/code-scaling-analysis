// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Calls into the standard library that run a slow function of the user. The type of the arguments looks harmless, such
// as an enum or a class that is trivial to copy, but the code of the library picks the function of the user.
//
// `slow` goes through a global table. This is how its cost is named in an ordinary call, and in an algorithm that gets
// a function object:
//
// CHECK: ex::ordinary O(count(table)) complete
// CHECK: ex::sorts_with_lambda O(count(table)*count(v)*log(count(v))) complete
//
// The enum has its own `<` and `==`, which are slow. Each of the first three uses one of them once.
//
// XFAIL: ex::larger O(count(table))
// XFAIL: ex::less_object O(count(table))
// XFAIL: ex::equal_optionals O(count(table))
// XFAIL: ex::sorts O(count(table)*count(v)*log(count(v)))
// XFAIL: ex::finds O(count(table)*count(v))
//
// The operator is not counted, but these are marked. See the case enum_operators for more of them.
//
// CHECK: ex::larger O(1) incomplete
// CHECK: ex::less_object O(1) incomplete
// CHECK: ex::equal_optionals O(1) incomplete
// CHECK: ex::sorts O(count(v)*log(count(v))) incomplete
// CHECK: ex::finds O(count(v)) incomplete
//
// controls: an enum without own operators, and one with a constant `<`. A pair of the slow enum is constant as well:
// the library compares its parts with `<=>`, which is the built-in one here.
//
// CHECK: ex::larger_plain O(1) complete
// CHECK: ex::larger_fast O(1) complete
// CHECK: ex::sorts_plain O(count(v)*log(count(v))) complete
// CHECK: ex::sorts_fast O(count(v)*log(count(v))) complete
// CHECK: ex::less_pairs O(1) complete
//
// For an `S &`, the constructor template fits better than the copy constructor, and loops to `s.k`. Control: for an
// `S const &`, the copy constructor runs.
//
// XFAIL: ex::emplaces O(s.k)
// CHECK: ex::pushes O(1) complete
//
// The same for an assignment: from elements that are not const, the slow template runs for each. Control: const
// elements take the copy assignment. It is trivial, so the library copies their memory instead.
//
// XFAIL: ex::copies O(count(table)*count(v))
// CHECK: ex::copies_const O(count(v)) complete
//
// Adding an element copies it, which is constant here. But a vector that grows moves its elements with the constructor
// template, which is slow. That is once per added element on average, as the vector doubles.
//
// XFAIL: ex::grows O(count(table))
//
// The class has its own `swap`, which runs for each pair of elements. Control: a class without one.
//
// XFAIL: ex::reverses O(count(table)*count(v))
// CHECK: ex::reverses_plain O(count(v)) complete
//
// The user specialized `std::less` and `std::default_delete` for these classes. Controls: a class for which that was
// not done.
//
// XFAIL: ex::sorts_pointers O(count(table)*count(v)*log(count(v)))
// XFAIL: ex::resets O(count(table))
// XFAIL: ex::destroys O(count(table))
// CHECK: ex::sorts_plain_pointers O(count(v)*log(count(v))) complete
// CHECK: ex::resets_plain O(1) complete
//
// Two of these vectors can have different memory resources. Then the elements of `b` are moved one by one. Control:
// with the default allocator, `a` takes over the memory of `b`.
//
// XFAIL: ex::moves_pmr O(count(b))
// CHECK: ex::moves_plain O(1) complete
//
// The library calls the lambda with one argument, so each element evaluates the default argument. Control: a constant
// default argument.
//
// XFAIL: ex::counts_with_default O(count(table)*count(v))
// CHECK: ex::counts_with_constant_default O(count(v)) complete
//
// Not in the library, but also a function of the user that runs without a sign: the copy of a `Reader` starts at the
// first element again, so it can have many more elements left than `z`. Like an argument that is converted, it is only
// known as the parameter. Controls: by reference, it is the same object, and the copy of a `Kept` starts where `z`
// does.
//
// XFAIL: ex::passes_copy O(count(by_value::x))
// CHECK: ex::passes_reference O(count(z)) complete
// CHECK: ex::passes_kept O(count(z)) complete

#include <algorithm>
#include <functional>
#include <memory>
#include <memory_resource>
#include <optional>
#include <utility>
#include <vector>

namespace ex {
std::vector<int> table;
int slow() {
    int sum = 0;
    for (int const x : table) {
        sum += x;
    }
    return sum;
}

enum class E { a, b };
bool operator<(E a, E b) { return static_cast<int>(a) + slow() < static_cast<int>(b); }
bool operator==(E a, E b) { return static_cast<int>(a) + slow() == static_cast<int>(b); }
enum class Plain { a, b };
enum class Fast { a, b };
bool operator<(Fast a, Fast b) { return static_cast<int>(a) > static_cast<int>(b); }

struct S {
    int k;
    S(S const &) = default;
    S(S &&) = default;
    S &operator=(S const &) = default;
    S &operator=(S &&) = default;
    template <class T> S(T &&t) : k{0} {
        for (int i = 0; i < t.k; ++i) {
            k += i;
        }
    }
};
struct Assigned {
    int k;
    Assigned(Assigned const &) = default;
    Assigned &operator=(Assigned const &) = default;
    template <class T> Assigned &operator=(T &&t) {
        k = t.k + slow();
        return *this;
    }
};
struct Moved {
    int k;
    Moved(Moved const &) = default;
    template <class T> Moved(T &&t) noexcept : k{t.k + slow()} {}
};
struct Swapped {
    int k;
    friend void swap(Swapped &a, Swapped &b) noexcept {
        int const k = a.k + slow();
        a.k = b.k;
        b.k = k;
    }
};
struct Compared {
    int k;
};
struct Deleted {
    int k;
};
struct Ordinary {
    int k;
};

struct Reader {
    int const *first;
    int const *at;
    int const *last;
    Reader(Reader const &other) : first{other.first}, at{other.first}, last{other.last} {}
    int const *begin() const { return at; }
    int const *end() const { return last; }
};
struct Kept {
    int const *first;
    int const *at;
    int const *last;
    Kept(Kept const &other) : first{other.first}, at{other.at}, last{other.last} {}
    int const *begin() const { return at; }
    int const *end() const { return last; }
};
} // namespace ex

template <> struct std::less<ex::Compared *> {
    bool operator()(ex::Compared const *a, ex::Compared const *b) const { return a->k + ex::slow() < b->k; }
};
template <> struct std::default_delete<ex::Deleted> {
    void operator()(ex::Deleted *p) const {
        ex::slow();
        delete p;
    }
};

namespace ex {
int ordinary() { return slow(); }
void sorts_with_lambda(std::vector<int> &v) {
    std::sort(v.begin(), v.end(), [](int a, int b) { return a + slow() < b; });
}

E larger(E a, E b) { return std::max(a, b); }
bool less_object(E a, E b) { return std::less<>{}(a, b); }
bool equal_optionals(std::optional<E> const &a, std::optional<E> const &b) { return a == b; }
void sorts(std::vector<E> &v) { std::sort(v.begin(), v.end()); }
bool finds(std::vector<E> const &v, E e) { return std::find(v.begin(), v.end(), e) != v.end(); }

Plain larger_plain(Plain a, Plain b) { return std::max(a, b); }
Fast larger_fast(Fast a, Fast b) { return std::max(a, b); }
void sorts_plain(std::vector<Plain> &v) { std::sort(v.begin(), v.end()); }
void sorts_fast(std::vector<Fast> &v) { std::sort(v.begin(), v.end()); }
bool less_pairs(std::pair<E, int> const &a, std::pair<E, int> const &b) { return a < b; }

void emplaces(std::vector<S> &a, S &s) { a.emplace_back(s); }
void pushes(std::vector<S> &a, S const &s) { a.push_back(s); }
void copies(std::vector<Assigned> &v, std::vector<Assigned> &to) { std::copy(v.begin(), v.end(), to.begin()); }
void copies_const(std::vector<Assigned> const &v, std::vector<Assigned> &to) {
    std::copy(v.begin(), v.end(), to.begin());
}
void grows(std::vector<Moved> &v, Moved const &x) { v.push_back(x); }

void reverses(std::vector<Swapped> &v) { std::reverse(v.begin(), v.end()); }
void reverses_plain(std::vector<Ordinary> &v) { std::reverse(v.begin(), v.end()); }

void sorts_pointers(std::vector<Compared *> &v) { std::sort(v.begin(), v.end(), std::less<Compared *>{}); }
void sorts_plain_pointers(std::vector<Ordinary *> &v) { std::sort(v.begin(), v.end(), std::less<Ordinary *>{}); }
void resets(std::unique_ptr<Deleted> &p) { p.reset(); }
void resets_plain(std::unique_ptr<Ordinary> &p) { p.reset(); }
void destroys() { std::unique_ptr<Deleted> const p{new Deleted{1}}; }

void moves_pmr(std::pmr::vector<int> &a, std::pmr::vector<int> &b) { a = std::move(b); }
void moves_plain(std::vector<int> &a, std::vector<int> &b) { a = std::move(b); }

auto counts_with_default(std::vector<int> const &v) {
    return std::count_if(v.begin(), v.end(), [](int x, int least = slow()) { return x > least; });
}
auto counts_with_constant_default(std::vector<int> const &v) {
    return std::count_if(v.begin(), v.end(), [](int x, int least = 1) { return x > least; });
}

int by_value(Reader x) {
    int sum = 0;
    for (int const i : x) {
        sum += i;
    }
    return sum;
}
int kept_by_value(Kept x) {
    int sum = 0;
    for (int const i : x) {
        sum += i;
    }
    return sum;
}
int by_reference(Reader const &x) {
    int sum = 0;
    for (int const i : x) {
        sum += i;
    }
    return sum;
}
int passes_copy(Reader const &z) { return by_value(z); }
int passes_reference(Reader const &z) { return by_reference(z); }
int passes_kept(Kept const &z) { return kept_by_value(z); }
} // namespace ex
