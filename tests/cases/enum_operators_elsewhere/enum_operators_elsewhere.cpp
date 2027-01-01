// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Known gaps: code for an enum with slow operators that is in another file, without a sign of that in the result. See
// enum_operators for the cases that are found.
//
// OPTION: std=c++17
//
// The instance is in another file, and its template arguments do not name the enum: only what the function object
// returns is one. The `+` for that goes through a table. Since C++20 the code of this algorithm is always there.
//
// XFAIL: ex::sums_hidden O(count(table)*count(v))
//
// The user wrote this function of the library for the enum, in another file. It can do anything.
//
// XFAIL: ex::sorts_specialized O(count(v)*log(count(v))) incomplete

#include <functional>
#include <list>
#include <numeric>
#include <vector>

namespace ex {
std::vector<int> table;
int slow() {
    int sum = 0;
    for (int const x : table)
        sum += x;
    return sum;
}

enum class Kept { a, b };
bool operator<(Kept a, Kept b) { return static_cast<int>(a) + slow() < static_cast<int>(b); }
int operator+(int a, Kept b) { return a + slow() + static_cast<int>(b); }
int operator+(Kept a, Kept b) { return static_cast<int>(a) + slow() + static_cast<int>(b); }
struct Keeps {
    Kept operator()(int x) const { return x == 0 ? Kept::a : Kept::b; }
};
using Iterator = std::vector<int>::const_iterator;
} // namespace ex

extern template int std::transform_reduce(ex::Iterator, ex::Iterator, int, std::plus<>, ex::Keeps);
template <> void std::list<ex::Kept>::sort();

namespace ex {
int sums_hidden(std::vector<int> const &v) {
    return std::transform_reduce(v.cbegin(), v.cend(), 0, std::plus<>{}, Keeps{});
}
void sorts_specialized(std::list<Kept> &v) { v.sort(); }
} // namespace ex
