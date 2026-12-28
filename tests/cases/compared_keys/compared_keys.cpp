// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What comparing or hashing one key costs is a part of every lookup: a tree of n elements compares log(n) times, and a
// hash table a constant number of times on average.
//
// A number, or a fixed number of those, is compared in one step.
//
// CHECK: ex::pair_key O(log(count(s))) complete
//
// Comparing or hashing a text or a vector goes through it. How long the keys are is not in the result, so that has to
// say that something is missing.
//
// CHECK: ex::text_key O(log(count(m))) incomplete
// CHECK: ex::text_literal O(log(count(m))) incomplete
// CHECK: ex::vector_key O(log(count(s))) incomplete
// CHECK: ex::text_hash O(1) incomplete
// CHECK: ex::text_in_other_type O(log(count(s))) incomplete
//
// `std::less` calls the operator of a class, and this one compares two numbers
//
// CHECK: ex::own_operator O(log(count(s))) complete
//
// A comparator that is given is called every time: this one is constant.
//
// CHECK: ex::by_id O(log(count(s))) complete
//
// This one adds up all elements of two keys. How many those are for a key in the tree is not known, so neither is what
// one call costs.
//
// CHECK: ex::by_sum O(log(count(s))*unknown(ex::BySum::operator())) incomplete
// CHECK: ex::by_sum_each O(count(v)*log(count(s))*unknown(ex::BySum::operator())) incomplete
//
// The number of digits is a loop without a known size, which runs in every call.
//
// CHECK: ex::by_digits O(log(count(s))*iter@N) incomplete
//
// also if the comparator inherits it, next to one of its own for something else
//
// CHECK: ex::by_inherited O(log(count(s))*iter@N) incomplete
//
// this one makes copies of the keys
//
// CHECK: ex::by_copy O(log(count(s))) incomplete
//
// the key is converted before each call, and the conversion counts the digits
//
// CHECK: ex::by_converted O(log(count(s))*iter@N) incomplete
//
// any function can be behind a pointer, also one that hashes
//
// CHECK: ex::by_pointer O(log(count(s))*unknown(std::set::key_compare)) incomplete
// CHECK: ex::hash_by_pointer O(unknown(std::unordered_set::hasher)) incomplete
//
// hashes and equality of the user
//
// CHECK: ex::own_hash O(1) complete
// CHECK: ex::slow_hash O(iter@N) incomplete
// CHECK: ex::slow_equal O(iter@N) incomplete
//
// To remove an element, a table needs its hash to find the bucket. A hash that is not `noexcept` is stored with the
// element, and one that is `noexcept` is computed again. A tree does not compare for that.
//
// CHECK: ex::slow_hash_erase O(1) complete
// CHECK: ex::hash_again_erase O(iter@N) incomplete
// CHECK: ex::by_digits_erase O(1) complete
//
// a specialization of `std::hash` is code of the user too
//
// CHECK: ex::special_hash O(iter@N) incomplete
//
// Elements that are copied or destroyed, or a value that is made with a loop
//
// CHECK: ex::adds_text O(log(count(m))) incomplete
// CHECK: ex::removes_vector O(log(count(m))) incomplete
// CHECK: ex::removes_vector_at O(1) incomplete
// CHECK: ex::makes_from_size O(log(count(m))) incomplete
// CHECK: ex::makes_empty O(log(count(m))) complete
// CHECK: ex::makes_with_loop O(log(count(m)) + unknown(ex::Table::Table)) incomplete

#include <cstddef>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ex {
struct Item {
    int id;
    bool operator<(Item const &other) const { return id < other.id; }
};
int digits(int x) {
    int n = 1;
    while (x >= 10) {
        x /= 10;
        ++n;
    }
    return n;
}
struct ById {
    bool operator()(Item const &a, Item const &b) const { return a.id < b.id; }
};
struct ByDigits {
    bool operator()(int a, int b) const { return digits(a) < digits(b); }
};
struct ByInherited : ByDigits {
    using ByDigits::operator();
    bool operator()(Item const &a, Item const &b) const { return a.id < b.id; }
};
struct BySum {
    static int sum(std::vector<int> const &v) {
        int result = 0;
        for (int const x : v) {
            result += x;
        }
        return result;
    }
    bool operator()(std::vector<int> const &a, std::vector<int> const &b) const { return sum(a) < sum(b); }
};
struct ByCopy {
    bool operator()(std::vector<int> a, std::vector<int> b) const { return a.size() < b.size(); }
};
struct Weight {
    Weight(Item const &item) : value{digits(item.id)} {}
    int value;
};
struct ByWeight {
    bool operator()(Weight const &a, Weight const &b) const { return a.value < b.value; }
};
struct FastHash {
    std::size_t operator()(int x) const { return static_cast<std::size_t>(x) % 7; }
};
struct SlowHash {
    std::size_t operator()(int x) const { return static_cast<std::size_t>(digits(x)); }
};
struct HashAgain {
    std::size_t operator()(int x) const noexcept { return static_cast<std::size_t>(digits(x)); }
};
struct SlowEqual {
    bool operator()(int a, int b) const { return digits(a) == digits(b); }
};
enum class Color { red, green };
struct Table {
    Table() {
        for (int i = 0; i < size; ++i) {
            sum += i;
        }
    }
    int size = 10;
    int sum = 0;
};
} // namespace ex

template <> struct std::hash<ex::Color> {
    std::size_t operator()(ex::Color c) const noexcept {
        return static_cast<std::size_t>(ex::digits(static_cast<int>(c)));
    }
};

namespace ex {
bool pair_key(std::set<std::pair<int, int>> const &s, int a, int b) { return s.contains({a, b}); }

int text_key(std::map<std::string, int> const &m, std::string const &key) { return m.find(key)->second; }
int text_literal(std::map<std::string, int> const &m) { return m.at("total"); }
bool vector_key(std::set<std::vector<int>> const &s, std::vector<int> const &key) { return s.contains(key); }
bool text_hash(std::unordered_set<std::string> const &s, std::string const &key) { return s.contains(key); }
bool text_in_other_type(std::set<std::string, std::less<>> const &s, std::string_view key) { return s.contains(key); }
bool own_operator(std::set<Item> const &s, Item key) { return s.contains(key); }

bool by_id(std::set<Item, ById> const &s, Item key) { return s.contains(key); }
bool by_digits(std::set<int, ByDigits> const &s, int key) { return s.contains(key); }
bool by_inherited(std::set<int, ByInherited> const &s, int key) { return s.contains(key); }
bool by_sum(std::set<std::vector<int>, BySum> const &s, std::vector<int> const &key) { return s.contains(key); }
int by_sum_each(std::set<std::vector<int>, BySum> const &s, std::vector<std::vector<int>> const &v) {
    int n = 0;
    for (auto const &key : v) {
        n += s.contains(key) ? 1 : 0;
    }
    return n;
}
bool by_copy(std::set<std::vector<int>, ByCopy> const &s, std::vector<int> const &key) { return s.contains(key); }
bool by_converted(std::set<Item, ByWeight> const &s, Item key) { return s.contains(key); }
bool by_pointer(std::set<int, bool (*)(int, int)> const &s, int key) { return s.contains(key); }
bool hash_by_pointer(std::unordered_set<int, std::size_t (*)(int)> const &s, int key) { return s.contains(key); }

bool own_hash(std::unordered_set<int, FastHash> const &s, int key) { return s.contains(key); }
bool slow_hash(std::unordered_set<int, SlowHash> const &s, int key) { return s.contains(key); }
bool slow_equal(std::unordered_set<int, FastHash, SlowEqual> const &s, int key) { return s.contains(key); }
void slow_hash_erase(std::unordered_set<int, SlowHash> &s) { s.erase(s.begin()); }
void hash_again_erase(std::unordered_set<int, HashAgain> &s) { s.erase(s.begin()); }
void by_digits_erase(std::set<int, ByDigits> &s) { s.erase(s.begin()); }
bool special_hash(std::unordered_set<Color> const &s, Color key) { return s.contains(key); }

void adds_text(std::map<int, std::string> &m, int key, std::string const &text) { m.emplace(key, text); }
void removes_vector(std::map<int, std::vector<std::string>> &m, int key) { m.erase(key); }
void removes_vector_at(std::map<int, std::vector<std::string>> &m) { m.erase(m.begin()); }
void makes_from_size(std::map<int, std::vector<int>> &m, int key, int n) { m.try_emplace(key, n); }
void makes_empty(std::map<int, std::vector<int>> &m, int key) { m[key].push_back(key); }
int makes_with_loop(std::map<int, Table> &m, int key) { return m[key].sum; }
} // namespace ex
