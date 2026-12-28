// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The program has its own `operator new`, which goes through a table. A new element of a set or map
// gets its memory from there, once. How long the table is cannot be said in terms of the caller.
//
// The library calls it in another way since C++20.
//
// OPTION: std=c++17
// OPTION: std=c++23
//
// CHECK: ex::adds O(log(count(s)) + unknown(operator new)) incomplete
// CHECK: ex::adds_hashed O(unknown(operator new)) incomplete
//
// controls: its `operator delete` is constant, and a lookup does not use memory
//
// CHECK: ex::removes O(log(count(s))) complete
// CHECK: ex::finds O(log(count(s))) complete

#include <cstddef>
#include <cstdlib>
#include <set>
#include <unordered_set>

int table[1000];
int size = 0;
int total() {
    int sum = 0;
    for (int i = 0; i < size; ++i) {
        sum += table[i];
    }
    return sum;
}
void *operator new(std::size_t n) { return std::malloc(n + static_cast<std::size_t>(total())); }
void operator delete(void *p) noexcept { std::free(p); }

namespace ex {
void adds(std::set<int> &s, int key) { s.insert(key); }
void adds_hashed(std::unordered_set<int> &s, int key) { s.insert(key); }
void removes(std::set<int> &s, int key) { s.erase(key); }
bool finds(std::set<int> const &s, int key) { return s.count(key) != 0; }
} // namespace ex
