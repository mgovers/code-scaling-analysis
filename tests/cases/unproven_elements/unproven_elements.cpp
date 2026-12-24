// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Adding an element to a map, where it is not certain which constructor or assignment makes the element, or how it gets
// its memory. The result has to say that something is missing. `total()` goes through a table: a result without a sign
// would leave that out.
//
// Copying a `Greedy` copies its bytes. But for an object that is not constant, the constructor that is a template is
// the better match, also if the object is a part of a pair.
//
// CHECK: ex::adds_greedy O(log(count(m))) incomplete
// CHECK: ex::adds_greedy_pair O(log(count(m))) incomplete
//
// the same for an assignment
//
// CHECK: ex::assigns_greedy O(log(count(m))) incomplete
//
// controls: without templates, it is a copy
//
// CHECK: ex::adds_plain O(log(count(m))) complete
// CHECK: ex::adds_plain_pair O(log(count(m))) complete
// CHECK: ex::assigns_plain O(log(count(m))) complete
//
// A new element for `m[key]`: the first constructor without parameters is not the one that runs, because its constraint
// does not hold.
//
// CHECK: ex::makes_constrained O(log(count(m))) incomplete
//
// The only one that can be called without arguments has a default argument, which calls `total()`.
//
// CHECK: ex::makes_with_default O(log(count(m))) incomplete
//
// control: one constructor without parameters, and one that needs an argument
//
// CHECK: ex::makes_plain O(log(count(m))) complete
//
// An allocator of the user can do anything when an element is added or removed.
//
// CHECK: ex::own_allocator O(log(count(m))) incomplete

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace ex {
std::vector<int> table;
int total() {
    int sum = 0;
    for (int const x : table) {
        sum += x;
    }
    return sum;
}

struct Greedy {
    Greedy() = default;
    Greedy(Greedy const &) = default;
    template <class T> Greedy(T &&) : value{total()} {}
    int value = 0;
};
struct GreedyAssignment {
    int value = 0;
    GreedyAssignment() = default;
    GreedyAssignment(GreedyAssignment const &) = default;
    GreedyAssignment &operator=(GreedyAssignment const &) = default;
    template <class T> GreedyAssignment &operator=(T &&) {
        value = total();
        return *this;
    }
};
struct Plain {
    int value;
};

template <bool isFast> struct Constrained {
    Constrained()
        requires isFast
    = default;
    Constrained()
        requires(!isFast)
        : value{total()} {}
    int value;
};
struct WithDefault {
    WithDefault(int x = total()) : value{x} {}
    int value;
};
struct WithConstructors {
    WithConstructors() {}
    WithConstructors(int x) : value{x + total()} {}
    int value = 0;
};

template <class T> struct Allocator {
    using value_type = T;
    Allocator() = default;
    template <class U> Allocator(Allocator<U> const &) {}
    T *allocate(std::size_t n) {
        total();
        return std::allocator<T>{}.allocate(n);
    }
    void deallocate(T *p, std::size_t n) { std::allocator<T>{}.deallocate(p, n); }
    bool operator==(Allocator const &) const = default;
};

void adds_greedy(std::map<int, Greedy> &m, int key, Greedy &value) { m.emplace(key, value); }
void adds_greedy_pair(std::map<int, Greedy> &m, std::pair<int, Greedy> &both) { m.emplace(both); }
void assigns_greedy(std::map<int, GreedyAssignment> &m, int key, GreedyAssignment &value) {
    m.insert_or_assign(key, value);
}
void adds_plain(std::map<int, Plain> &m, int key, Plain &value) { m.emplace(key, value); }
void adds_plain_pair(std::map<int, Plain> &m, std::pair<int, Plain> &both) { m.emplace(both); }
void assigns_plain(std::map<int, Plain> &m, int key, Plain &value) { m.insert_or_assign(key, value); }

int makes_constrained(std::map<int, Constrained<false>> &m, int key) { return m[key].value; }
int makes_with_default(std::map<int, WithDefault> &m, int key) { return m[key].value; }
int makes_plain(std::map<int, WithConstructors> &m, int key) { return m[key].value; }

using OwnMap = std::map<int, int, std::less<>, Allocator<std::pair<int const, int>>>;
void own_allocator(OwnMap &m, int key) { m.emplace(key, 1); }
} // namespace ex
