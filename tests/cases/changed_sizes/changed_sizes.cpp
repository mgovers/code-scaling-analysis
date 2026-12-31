// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Loops up to the size of a container that they change. The size from the start only says how long they run if the
// container does not get larger.
//
// Known gaps: these can go on for much longer, and nothing says so about the loop. With sizes 1 and 100, and a swap in
// only the first iteration, a loop runs 100 times. If every iteration adds an element, it does not end.
//
// XFAIL: ex::swaps_sometimes O(iter@N)
// XFAIL: ex::swaps_once O(iter@N)
// XFAIL: ex::appends_range O(iter@N)
// XFAIL: ex::adds_by_inserter O(iter@N)
// XFAIL: ex::adds_by_key O(iter@N)
// XFAIL: ex::adds_behind_pointer O(iter@N)
//
// Closing the gaps must not cost the loops below their size.
//
// Swaps that a later one undoes: the loop runs at most two iterations more than the size from the start.
//
// CHECK: ex::swaps_every_time O(count(v)) complete
// CHECK: ex::swaps_every_second_time O(count(v)) complete
// CHECK: ex::swaps_after_first O(count(v)) complete
// CHECK: ex::swaps_if_asked O(count(v)) complete
// CHECK: ex::swaps_and_swaps_back O(count(v)) complete
//
// Reading both at `i` is only valid up to the smaller size.
//
// CHECK: ex::swaps_with_smaller_element O(count(v)) complete
//
// The loop ends after the swap.
//
// CHECK: ex::swaps_and_stops O(count(v)) complete
// CHECK: ex::swaps_and_returns O(count(v)) complete
// CHECK: ex::swaps_until_done O(count(v)) complete
//
// The size stays the same or gets smaller, or it is not read again.
//
// CHECK: ex::swaps_elements O(count(v)) complete
// CHECK: ex::swaps_arrays O(1) incomplete
// CHECK: ex::empties O(count(v)) complete
// CHECK: ex::swaps_in_range_loop O(count(v)) complete
// CHECK: ex::swaps_with_kept_size O(size) complete
// CHECK: ex::sorts_list O(count(l)^2*log(count(l))) complete
// CHECK: ex::Grid::fills O(count(cells)) complete
//
// The row can get larger, but not larger than the longest one, which `rows[...]` stands for.
//
// CHECK: ex::swaps_rows O(count(rows[...])) complete
//
// The inner loop would go beyond the end of `next` if that is smaller.
//
// CHECK: ex::swaps_after_inner_loop O(count(row)*n) complete
//
// Looking up a key can add it, but that does not change the element of another key.
//
// CHECK: ex::sums_row O(count(rows[...])) complete
// CHECK: ex::sums_ordered_row O(count(rows[...])*log(count(rows))) complete
// CHECK: ex::counts_to_value O(degree[...]*log(count(degree))) complete
// CHECK: ex::looks_up_other_rows O(count(rows[...])) complete
// CHECK: ex::counts_next O(count(ways[...])) complete
//
// Nothing is added if the key is there.
//
// CHECK: ex::reads_by_key O(count(m)) complete

#include <array>
#include <cstddef>
#include <iterator>
#include <list>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ex {

using Values = std::vector<int>;
using Rows = std::unordered_map<int, Values>;

void swaps_sometimes(Values &v, Values &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] == 0) {
            v.swap(w);
        }
    }
}
void swaps_once(Values &v, Values &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i == 0) {
            std::swap(v, w);
        }
    }
}
void appends_range(Values &v, std::array<int, 1> const &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        v.append_range(w);
    }
}
void adds_by_inserter(Values &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        *std::back_inserter(v) = 0;
    }
}
void adds_by_key(std::unordered_map<std::size_t, int> &m) {
    for (std::size_t i = 0; i < m.size(); ++i) {
        m[i] = 0;
    }
}
void adds_behind_pointer(std::list<int> *l) {
    for (int const x : *l) {
        l->push_back(x);
    }
}

void swaps_every_time(Values &v, Values &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        v.swap(w);
    }
}
void swaps_every_second_time(Values &v, Values &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i % 2 == 0) {
            v.swap(w);
        }
    }
}
void swaps_after_first(Values &v, Values &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i > 0) {
            v.swap(w);
        }
    }
}
void swaps_with_smaller_element(Values &v, Values &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] < w[i]) {
            v.swap(w);
        }
    }
}
void sorts_list(std::list<int> &l) {
    for (std::size_t i = 0; i < l.size(); ++i) {
        l.sort();
    }
}
int reads_by_key(std::unordered_map<int, int> &m) {
    int sum = 0;
    for (auto const &[key, value] : m) {
        sum += m[key];
    }
    return sum;
}
void counts_next(std::vector<std::unordered_map<int, int>> &ways, std::size_t i) {
    for (auto const &[sum, count] : ways[i]) {
        ways[i + 1][sum] += count;
    }
}
void swaps_if_asked(Values &v, Values &w, bool is_asked) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (is_asked) {
            v.swap(w);
        }
    }
}
void swaps_and_swaps_back(Values &v, Values &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] == 0) {
            v.swap(w);
            v.swap(w);
        }
    }
}
void swaps_until_done(Values &v, Values &w) {
    bool done = false;
    for (std::size_t i = 0; !done && i < v.size(); ++i) {
        if (v[i] == 0) {
            v.swap(w);
            done = true;
        }
    }
}

void swaps_elements(Values &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] < v[0]) {
            std::swap(v[0], v[i]);
        }
    }
}
void swaps_rows(std::vector<Values> &rows, std::size_t other) {
    for (std::size_t i = 0; i < rows[0].size(); ++i) {
        if (i == 0) {
            std::swap(rows[0], rows[other]);
        }
    }
}
void swaps_arrays(std::array<int, 9> &a, std::array<int, 9> &b) {
    for (std::size_t i = 0; i < a.size(); ++i) {
        std::swap(a, b);
    }
}
void swaps_and_stops(Values &v, Values &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] == 0) {
            v.swap(w);
            break;
        }
    }
}
bool swaps_and_returns(Values &v, Values &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] == 0) {
            v.swap(w);
            return true;
        }
    }
    return false;
}
void empties(Values &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] == 0) {
            Values{}.swap(v);
        }
    }
}
void swaps_in_range_loop(Values &v, Values &w) {
    for (int const x : v) {
        v.swap(w);
    }
}
void swaps_with_kept_size(Values &v, Values &w) {
    std::size_t const size = v.size();
    for (std::size_t i = 0; i < size; ++i) {
        if (i == 0) {
            v.swap(w);
        }
    }
}
void swaps_after_inner_loop(Values &row, Values &next, int n) {
    for (int k = 0; k < n; ++k) {
        for (std::size_t i = 0; i < row.size(); ++i) {
            next[i] = row[i];
        }
        row.swap(next);
    }
}
struct Grid { // of a fixed size
    Values cells;
    void swap(int i, int j) { std::swap(cells[i], cells[j]); }
    void fills() {
        for (std::size_t i = 0; i < cells.size(); ++i) {
            swap(0, 1);
        }
    }
};

int sums_row(Rows &rows, int key) {
    int sum = 0;
    for (std::size_t i = 0; i < rows[key].size(); ++i) {
        sum += rows[key][i];
    }
    return sum;
}
int sums_ordered_row(std::map<int, Values> &rows, int key) {
    int sum = 0;
    for (auto it = rows[key].begin(); it != rows[key].end(); ++it) {
        sum += *it;
    }
    return sum;
}
int counts_to_value(std::map<int, int> &degree, int key) {
    int sum = 0;
    for (int i = 0; i < degree[key]; ++i) {
        sum += i;
    }
    return sum;
}
std::size_t looks_up_other_rows(std::unordered_map<int, std::unordered_set<int>> &rows, int key) {
    std::size_t sum = 0;
    for (int const other : rows[key]) {
        sum += rows[other].size();
    }
    return sum;
}

} // namespace ex
