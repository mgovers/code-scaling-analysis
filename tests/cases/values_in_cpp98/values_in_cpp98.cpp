// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// In C++98, `m[key]` makes a value, copies it into the new element and destroys the first one. Since C++11 the value is
// made in place. The copies and the destructor go through a table, and are unknown in terms of the caller.
//
// OPTION: std=c++98
//
// CHECK: ex::copies O(log(count(m)) + unknown(ex::Copied::Copied)) incomplete
// CHECK: ex::destroys O(log(count(m)) + unknown(ex::Destroyed::~Destroyed)) incomplete
//
// controls: copying and destroying a number, or a container without elements
//
// CHECK: ex::number O(log(count(m))) complete
// CHECK: ex::looks_up O(log(count(m))) complete

#include <map>
#include <vector>

namespace ex {
std::vector<int> table;
int total() {
    int sum = 0;
    for (std::size_t i = 0; i < table.size(); ++i) {
        sum += table[i];
    }
    return sum;
}

struct Copied {
    Copied() : value(0) {}
    Copied(Copied const &other) : value(other.value + total()) {}
    int value;
};
struct Destroyed {
    Destroyed() : value(0) {}
    ~Destroyed() { table.push_back(total()); }
    int value;
};

int copies(std::map<int, Copied> &m, int key) { return m[key].value; }
int destroys(std::map<int, Destroyed> &m, int key) { return m[key].value; }
int number(std::map<int, int> &m, int key) { return m[key]; }
bool looks_up(std::map<int, Copied> const &m, int key) { return m.find(key) != m.end(); }
} // namespace ex
