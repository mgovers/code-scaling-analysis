// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Elements that have parts of their own. The steps through the container that is called are in the logarithm, but those
// through a container in the element are not: destroying or copying that one is linear in its size, which has no name
// here, so the result has to say that something is missing.
//
// CHECK: ex::removes_set O(log(count(m))) incomplete
// CHECK: ex::removes_set_at O(1) incomplete
// CHECK: ex::copies_set O(log(count(m))) incomplete
// CHECK: ex::from_range O(log(count(m))) incomplete
// CHECK: ex::copies_key O(log(count(m))) incomplete
// CHECK: ex::removes_in_pair O(log(count(m))) incomplete
// CHECK: ex::removes_in_optional O(log(count(m))) incomplete
//
// A tree in which the elements are trees of the same type
//
// CHECK: ex::removes_tree O(log(count(m))) incomplete
//
// What is in a `std::any` is destroyed by a function that is not known. That is not a comparison or a hash, so it must
// not be called one.
//
// CHECK: ex::removes_any O(log(count(m))) incomplete
//
// controls: a new value has no elements yet, also in a class of the user. It is made in place, so its destructor does
// not run.
//
// CHECK: ex::makes_set O(log(count(m))) complete
// CHECK: ex::makes_parts O(log(count(m))) complete
// CHECK: ex::makes_parts_hashed O(1) complete
// CHECK: ex::makes_destroyed O(log(count(m))) complete
//
// But the comparator and the hash make a value of the same class from the key. That is a temporary object, which is
// destroyed: in every step of the tree, and once for the hash.
//
// CHECK: ex::makes_temporaries O(log(count(m))*unknown(ex::Rank::~Rank)) incomplete
// CHECK: ex::tries_temporaries O(log(count(m))*unknown(ex::Rank::~Rank)) incomplete
// CHECK: ex::hashes_temporary O(unknown(ex::Rank::~Rank)) incomplete
//
// Destroying an element that is there also runs the destructor.
//
// CHECK: ex::removes_destroyed O(log(count(m))*unknown(ex::Destroyed::~Destroyed)) incomplete
//
// A new pointer is null, but its deleter is made too. Removing an element calls the deleter. That also goes for a
// pointer in a class of the user, for which the compiler writes the functions.
//
// CHECK: ex::makes_pointer O(log(count(m)) + unknown(ex::Deleter::Deleter)) incomplete
// CHECK: ex::makes_holder O(log(count(m)) + unknown(ex::Deleter::Deleter)) incomplete
// CHECK: ex::removes_holder O(log(count(m))*unknown(ex::Deleter::operator())) incomplete
// CHECK: ex::removes_pointer_at O(unknown(ex::Destroyed::~Destroyed)) incomplete
//
// controls: the standard deleter of a number, and one of an object with parts, which are gone through
//
// CHECK: ex::makes_plain_pointer O(log(count(m))) complete
// CHECK: ex::removes_plain_pointer O(log(count(m))) complete
// CHECK: ex::removes_pointer_to_set O(log(count(m))) incomplete
//
// A hint can be wrong, so in the worst case the tree is searched, also if equal elements are allowed.
//
// CHECK: ex::with_hint O(log(count(m))) complete
// CHECK: ex::pair_with_hint O(log(count(m))) complete

#include <any>
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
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

struct Tree {
    std::map<int, Tree> children;
};
struct Parts {
    std::map<int, int> counts;
    std::shared_ptr<int> shared;
    std::vector<std::string> names;
    std::optional<std::string> name;
};
struct Destroyed {
    int value = 0;
    ~Destroyed() { table.push_back(total()); }
};
struct Rank {
    int value = 0;
    Rank() = default;
    Rank(int x) : value{x} {}
    ~Rank() { table.push_back(total()); }
};
struct ByRank {
    bool operator()(Rank const &a, Rank const &b) const { return a.value < b.value; }
};
struct HashRank {
    std::size_t operator()(Rank const &a) const { return static_cast<std::size_t>(a.value); }
};

struct Deleter {
    Deleter() { table.push_back(total()); }
    void operator()(int *p) const {
        table.push_back(total());
        delete p;
    }
};
struct Holder {
    std::unique_ptr<int, Deleter> pointer;
};

void removes_set(std::map<int, std::set<int>> &m, int key) { m.erase(key); }
void removes_set_at(std::unordered_map<int, std::set<int>> &m) { m.erase(m.begin()); }
void copies_set(std::map<int, std::set<int>> &m, int key, std::set<int> const &s) { m.emplace(key, s); }
void from_range(std::map<int, std::set<int>> &m, int key, int const *first, int const *last) {
    m.try_emplace(key, first, last);
}
void copies_key(std::set<std::set<int>> &m, std::set<int> const &key) { m.insert(key); }
void removes_in_pair(std::map<int, std::pair<int, std::set<int>>> &m, int key) { m.erase(key); }
void removes_in_optional(std::map<int, std::optional<std::set<int>>> &m, int key) { m.erase(key); }
void removes_tree(std::map<int, Tree> &m, int key) { m.erase(key); }
void removes_any(std::map<int, std::any> &m, int key) { m.erase(key); }

void makes_set(std::map<int, std::set<int>> &m, int key) { m[key]; }
void makes_parts(std::map<int, Parts> &m, int key) { m[key]; }
void makes_parts_hashed(std::unordered_map<int, Parts> &m, int key) { m.try_emplace(key); }
void makes_destroyed(std::map<int, Destroyed> &m, int key) { m[key]; }
void makes_temporaries(std::map<int, Rank, ByRank> &m, int key) { m[key]; }
void tries_temporaries(std::map<int, Rank, ByRank> &m, int key) { m.try_emplace(key); }
void hashes_temporary(std::unordered_map<int, Rank, HashRank> &m, int key) { m[key]; }
void removes_destroyed(std::map<int, Destroyed> &m, int key) { m.erase(key); }

void makes_pointer(std::map<int, std::unique_ptr<int, Deleter>> &m, int key) { m[key]; }
void makes_holder(std::map<int, Holder> &m, int key) { m[key]; }
void removes_holder(std::map<int, Holder> &m, int key) { m.erase(key); }
void removes_pointer_at(std::map<int, std::unique_ptr<Destroyed>> &m) { m.erase(m.begin()); }
void makes_plain_pointer(std::map<int, std::unique_ptr<int>> &m, int key) { m[key]; }
void removes_plain_pointer(std::map<int, std::unique_ptr<int>> &m, int key) { m.erase(key); }
void removes_pointer_to_set(std::map<int, std::unique_ptr<std::set<int>>> &m, int key) { m.erase(key); }

void with_hint(std::multimap<int, int> &m, int key) { m.emplace_hint(m.end(), key, 1); }
void pair_with_hint(std::multimap<int, int> &m, int key) { m.insert(m.end(), std::pair<int, int>(key, 1)); }
} // namespace ex
