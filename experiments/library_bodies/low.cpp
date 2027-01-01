// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// EXPERIMENT, never merged. Smaller forms of two results of tests/cases that lost every sign but iter@N.
#include <numeric>
#include <string>
#include <utility>
#include <vector>
using Strings = std::vector<std::string>;
using Rows = std::vector<std::vector<int>>;
// Appends each element once.
// RIGHT: text O(count(v) + total(v))
std::string text(Strings const &v) { return std::accumulate(v.begin(), v.end(), std::string{}); }
// RIGHT: append O(count(b))
std::string append(std::string a, std::string const &b) { return std::move(a) + b; }
// RIGHT: append_own O(count(b))
void append_own(std::string &a, std::string const &b) { a.append(b); }
// The function copies what it is given: the sum so far, which is moved into its parameter.
// RIGHT: rows O(count(v))
std::vector<int> rows(Rows const &v) {
    return std::accumulate(v.begin(), v.end(), std::vector<int>{},
                           [](std::vector<int> a, std::vector<int> const &) { return a; });
}
