// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A member function that is named after an algorithm walks its object, and not its argument.
//
// CHECK: ex::find_char O(count(text))
// CHECK: ex::remove_value O(count(values))
//
// an array of 1000 elements, which is in its type
//
// CHECK: ex::fill_all O(1)
//
// once for every element of another container: a product, also when the argument is that element
//
// CHECK: ex::find_each O(count(pattern)*count(text))
// CHECK: ex::remove_each O(count(l)*count(values))
//
// the element that the predicate gets is one of the object: all rows, and the elements of all of them
//
// CHECK: ex::remove_rows O(count(rows) + total(rows))
//
// the object is a part itself: every name is searched once
//
// CHECK: ex::find_in_each O(count(names) + total(names))
//
// controls: the algorithms themselves
//
// CHECK: ex::algorithm_find_each O(count(pattern)*count(text))

#include <algorithm>
#include <array>
#include <list>
#include <string>
#include <vector>

namespace ex {
bool find_char(std::string const &text, char c) { return text.find(c) != std::string::npos; }
void fill_all(std::array<int, 1000> &a, int value) { a.fill(value); }
void remove_value(std::list<int> &values, int x) { values.remove(x); }

int find_each(std::string const &text, std::string const &pattern) {
    int n = 0;
    for (char c : pattern) {
        n += text.find(c) != std::string::npos ? 1 : 0;
    }
    return n;
}
void remove_each(std::list<int> &l, std::vector<int> const &values) {
    for (int x : values) {
        l.remove(x);
    }
}
void remove_rows(std::list<std::vector<int>> &rows) {
    rows.remove_if([](std::vector<int> const &row) {
        int sum = 0;
        for (int x : row) {
            sum += x;
        }
        return sum == 0;
    });
}
int find_in_each(std::vector<std::string> const &names, char c) {
    int n = 0;
    for (auto const &name : names) {
        n += name.find(c) != std::string::npos ? 1 : 0;
    }
    return n;
}
int algorithm_find_each(std::string const &text, std::string const &pattern) {
    int n = 0;
    for (char c : pattern) {
        n += std::find(text.begin(), text.end(), c) != text.end() ? 1 : 0;
    }
    return n;
}
} // namespace ex
