// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Adding an element to a map, where it takes some care to see which constructor or assignment makes the element, or how
// it gets its memory. That function runs once, after the search, so its cost is added to the logarithm. It calls
// `total()`, which goes through a table. That cannot be said in terms of the caller, so the function is unknown.
//
// Copying a `Greedy` copies its bytes. But for an object that is not constant, the constructor that is a template is
// the better match, also if the object is a part of a pair.
//
// CHECK: ex::adds_greedy O(log(count(m)) + unknown(ex::Greedy::Greedy)) incomplete
// CHECK: ex::adds_greedy_pair O(log(count(m)) + unknown(ex::Greedy::Greedy)) incomplete
//
// the same for an assignment
//
// CHECK: ex::assigns_greedy O(log(count(m)) + unknown(ex::GreedyAssignment::operator=)) incomplete
//
// This one is assigned with a function of its base, which takes it when it is not constant.
//
// CHECK: ex::assigns_from_base O(log(count(m)) + unknown(ex::Base::operator=)) incomplete
//
// A copy that goes through a table: of a value, of a part of a pair, and of a key
//
// CHECK: ex::adds_costly O(log(count(m)) + unknown(ex::Costly::Costly)) incomplete
// CHECK: ex::adds_costly_pair O(log(count(m)) + unknown(ex::Costly::Costly)) incomplete
// CHECK: ex::inserts_costly O(log(count(m)) + unknown(ex::Costly::Costly)) incomplete
// CHECK: ex::costly_key O(log(count(m)) + unknown(ex::Costly::Costly)) incomplete
// CHECK: ex::tries_costly_key O(log(count(m)) + unknown(ex::Costly::Costly)) incomplete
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
// CHECK: ex::makes_constrained O(log(count(m)) + unknown(ex::Constrained::Constrained)) incomplete
//
// The only one that can be called without arguments has a default argument, which calls `total()`.
//
// CHECK: ex::makes_with_default O(log(count(m)) + unknown(ex::total)) incomplete
//
// control: one constructor without parameters, and one that needs an argument
//
// CHECK: ex::makes_plain O(log(count(m))) complete
//
// An allocator of the user can do anything when an element is added or removed.
//
// CHECK: ex::own_allocator O(log(count(m)) + unknown(ex::Allocator::allocate)) incomplete
// CHECK: ex::any_resource O(log(count(s))) incomplete
//
// control: only reading does not use it
//
// CHECK: ex::reads_any_resource O(log(count(s))) complete

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <memory_resource>
#include <set>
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
struct Derived;
struct Base {
    int value = 0;
    Base() = default;
    Base(Base const &) = default;
    Base &operator=(Base const &) = default;
    void operator=(Derived &);
};
struct Derived : Base {
    using Base::operator=;
};
void Base::operator=(Derived &) { value = total(); }
struct Costly {
    Costly() = default;
    Costly(Costly const &other) : value{other.value + total()} {}
    int value = 0;
};
struct ByValue {
    bool operator()(Costly const &a, Costly const &b) const { return a.value < b.value; }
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
void assigns_from_base(std::map<int, Derived> &m, int key, Derived &value) { m.insert_or_assign(key, value); }
void adds_costly(std::map<int, Costly> &m, int key, Costly const &value) { m.emplace(key, value); }
void adds_costly_pair(std::map<int, std::pair<int, Costly>> &m, int key, std::pair<int, Costly> const &both) {
    m.emplace(key, both);
}
void inserts_costly(std::map<int, Costly> &m, std::pair<int const, Costly> const &both) { m.insert(both); }
int costly_key(std::map<Costly, int, ByValue> &m, Costly const &key) { return m[key]; }
void tries_costly_key(std::map<Costly, int, ByValue> &m, Costly const &key) { m.try_emplace(key, 1); }
void adds_plain(std::map<int, Plain> &m, int key, Plain &value) { m.emplace(key, value); }
void adds_plain_pair(std::map<int, Plain> &m, std::pair<int, Plain> &both) { m.emplace(both); }
void assigns_plain(std::map<int, Plain> &m, int key, Plain &value) { m.insert_or_assign(key, value); }

int makes_constrained(std::map<int, Constrained<false>> &m, int key) { return m[key].value; }
int makes_with_default(std::map<int, WithDefault> &m, int key) { return m[key].value; }
int makes_plain(std::map<int, WithConstructors> &m, int key) { return m[key].value; }

using OwnMap = std::map<int, int, std::less<>, Allocator<std::pair<int const, int>>>;
void any_resource(std::pmr::set<int> &s, int key) { s.insert(key); }
bool reads_any_resource(std::pmr::set<int> const &s, int key) { return s.contains(key); }
void own_allocator(OwnMap &m, int key) { m.emplace(key, 1); }
} // namespace ex
