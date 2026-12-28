// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The program has its own `operator delete`, which goes through a table. How long that is cannot be said in terms of
// the caller. Removing by key counts what happens to an element in each step of the search, which is too high.
//
// The library calls the `operator delete` that also gets the size. That is not replaced, so it calls the other one.
//
// The library calls it in another way since C++20.
//
// OPTION: std=c++17
// OPTION: std=c++23
//
// CHECK: ex::removes O(log(count(s))*unknown(operator delete)) incomplete
//
// Adding a number does not run it. The library would call it if copying the element fails, but that is not possible
// here. The tool does not see that, so its result is too high.
//
// XFAIL: ex::adds O(log(count(s))) complete
//
// control: a lookup does not use memory
//
// CHECK: ex::finds O(log(count(s))) complete

#include <cstddef>
#include <cstdlib>
#include <set>

int table[1000];
int size = 0;
int total() {
    int sum = 0;
    for (int i = 0; i < size; ++i) {
        sum += table[i];
    }
    return sum;
}
void *operator new(std::size_t n) { return std::malloc(n); }
void operator delete(void *p) noexcept {
    total();
    std::free(p);
}

namespace ex {
void adds(std::set<int> &s, int key) { s.insert(key); }
void removes(std::set<int> &s, int key) { s.erase(key); }
bool finds(std::set<int> const &s, int key) { return s.count(key) != 0; }
} // namespace ex
