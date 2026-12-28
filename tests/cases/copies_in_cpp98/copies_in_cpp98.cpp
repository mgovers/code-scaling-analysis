// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Before C++11, nothing can be moved. A vector that has to grow copies all rows that are in it, and one of those can be
// much larger than the row that is added. So count(row) is too low for `push_back`, and the copy is listed.
//
// OPTION: std=c++98
// OPTION: std=c++03
//
// CHECK: ex::pushes O(1) incomplete
// CHECK: ex::pushes_in_loop O(n) incomplete
// CHECK: ex::pushes_in_map O(log(count(m))) incomplete
//
// a gap: a deque that grows leaves its rows where they are
//
// CHECK: ex::pushes_to_deque O(1) incomplete
// XFAIL: ex::pushes_to_deque O(count(row)) complete
//
// controls: here, only the row itself is copied
//
// CHECK: ex::constructs O(count(row)) complete
// CHECK: ex::assigns O(count(row)) complete

#include <deque>
#include <map>
#include <vector>

namespace ex {
typedef std::vector<int> Row;
typedef std::vector<Row> Rows;

void pushes(Rows &rows, Row const &row) { rows.push_back(row); }
void pushes_in_loop(Rows &rows, Row const &row, int n) {
    for (int i = 0; i < n; ++i) {
        rows.push_back(row);
    }
}
void pushes_in_map(std::map<int, Rows> &m, int k, Row const &row) { m.find(k)->second.push_back(row); }
void pushes_to_deque(std::deque<Row> &rows, Row const &row) { rows.push_back(row); }

void constructs(Row const &row) { Row copy(row); }
void assigns(Row &other, Row const &row) { other = row; }
} // namespace ex
