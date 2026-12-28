// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The program says that it has its own `operator new` and `operator delete`, but they are in another file. What they
// cost is not known, so a change of a set is not counted.
//
// OPTION: std=c++17
// OPTION: std=c++23
//
// CHECK: ex::adds O(log(count(s))) incomplete
// CHECK: ex::removes_at O(1) incomplete
//
// control: a lookup does not use memory
//
// CHECK: ex::finds O(log(count(s))) complete

#include <cstddef>
#include <set>

void *operator new(std::size_t n);
void operator delete(void *p) noexcept;

namespace ex {
void adds(std::set<int> &s, int key) { s.insert(key); }
void removes_at(std::set<int> &s) { s.erase(s.begin()); }
bool finds(std::set<int> const &s, int key) { return s.count(key) != 0; }
} // namespace ex
