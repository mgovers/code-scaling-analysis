// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// How a loop over rows is written does not change what it costs: every function visits each row and entry once.
//
// The rows are parts of one vector: row i is from `offsets[i]` to `offsets[i + 1]`, and `offsets[0]` is 0.
//
// CHECK: ex::offsets_direct O(n + total(offsets[...])) complete
// CHECK: ex::offsets_shifted O(n + total(offsets[...])) complete
// CHECK: ex::offsets_at O(n + total(offsets.at(...))) complete
// CHECK: ex::offsets_iota O(count(views::iota(...)) + total(views::iota(...))) complete
// CHECK: ex::offsets_subspan O(n + total(all.subspan(...))) complete
// XFAIL: ex::offsets_in_locals O(n + total(offsets[...])) complete
// XFAIL: ex::offsets_while O(n + total(offsets[...])) complete
// XFAIL: ex::offsets_pointer O(n + total(*(...))) complete
// XFAIL: ex::offsets_accumulate O(n + total(offsets[...])) complete
// XFAIL: ex::offsets_pairwise O(count(offsets | views::pairwise) + total(end)) complete
//
// Right by accident. The inner loop goes on where it stopped, but is taken to start at 0 for every row, which adds up
// the ends of the rows: too high. That sum is named like the number of entries, which is too low for it: the README
// documents both meanings of `total(offsets[...])`. If such a loop from 0 is multiplied instead, the answer
// becomes `O(n*offsets[...])`, which is too high.
//
// ACCIDENTAL: ex::offsets_running O(n + total(offsets[...])) complete
//
// Every row is a vector of its own.
//
// CHECK: ex::rows_range_for O(count(rows) + total(rows)) complete
// CHECK: ex::rows_iterator O(count(rows) + total(rows)) complete
// CHECK: ex::rows_index O(count(rows) + total(rows[...])) complete
// CHECK: ex::rows_two_indices O(count(rows) + total(rows[...])) complete
// CHECK: ex::rows_for_each O(count(rows) + total(rows)) complete
// CHECK: ex::rows_accumulate O(count(rows) + total(rows)) complete
// CHECK: ex::rows_function O(count(rows) + total(rows)) complete
// XFAIL: ex::rows_function_by_index O(count(rows) + total(rows[...])) complete
// XFAIL: ex::rows_named O(count(rows) + total(rows[...])) complete
// XFAIL: ex::rows_join O(count(rows) + total(rows)) complete

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <ranges>
#include <span>
#include <vector>

namespace ex {
using Row = std::vector<int>;
using Rows = std::vector<Row>;

int offsets_direct(std::vector<int> const &offsets, std::vector<int> const &values, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (int k = offsets[i]; k < offsets[i + 1]; ++k) {
            sum += values[k];
        }
    }
    return sum;
}

int offsets_shifted(std::vector<int> const &offsets, std::vector<int> const &values, int n) {
    int sum = 0;
    for (int i = 1; i <= n; ++i) {
        for (int k = offsets[i - 1]; k < offsets[i]; ++k) {
            sum += values[k];
        }
    }
    return sum;
}

int offsets_running(std::vector<int> const &offsets, std::vector<int> const &values, int n) {
    int sum = 0;
    int k = 0;
    for (int i = 0; i < n; ++i) {
        for (; k < offsets[i + 1]; ++k) {
            sum += values[k];
        }
    }
    return sum;
}

int offsets_at(std::vector<int> const &offsets, std::vector<int> const &values, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (int k = offsets.at(i); k < offsets.at(i + 1); ++k) {
            sum += values[k];
        }
    }
    return sum;
}

int offsets_iota(std::vector<int> const &offsets, std::vector<int> const &values, int n) {
    int sum = 0;
    for (int i : std::views::iota(0, n)) {
        for (int k : std::views::iota(offsets[i], offsets[i + 1])) {
            sum += values[k];
        }
    }
    return sum;
}

int offsets_subspan(std::vector<int> const &offsets, std::vector<int> const &values, int n) {
    int sum = 0;
    std::span<int const> const all{values};
    for (int i = 0; i < n; ++i) {
        for (int value : all.subspan(offsets[i], offsets[i + 1] - offsets[i])) {
            sum += value;
        }
    }
    return sum;
}

int offsets_in_locals(std::vector<int> const &offsets, std::vector<int> const &values, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        int const begin = offsets[i];
        int const end = offsets[i + 1];
        for (int k = begin; k < end; ++k) {
            sum += values[k];
        }
    }
    return sum;
}

int offsets_while(std::vector<int> const &offsets, std::vector<int> const &values, int n) {
    int sum = 0;
    int i = 0;
    while (i < n) {
        int k = offsets[i];
        while (k < offsets[i + 1]) {
            sum += values[k];
            ++k;
        }
        ++i;
    }
    return sum;
}

int offsets_pointer(std::vector<int> const &offsets, std::vector<int> const &values, int n) {
    int const *first = offsets.data();
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (int k = *(first + i); k < *(first + i + 1); ++k) {
            sum += values[k];
        }
    }
    return sum;
}

int offsets_accumulate(std::vector<int> const &offsets, std::vector<int> const &values, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        sum += std::accumulate(values.begin() + offsets[i], values.begin() + offsets[i + 1], 0);
    }
    return sum;
}

int offsets_pairwise(std::vector<int> const &offsets, std::vector<int> const &values) {
    int sum = 0;
    for (auto const [begin, end] : offsets | std::views::pairwise) {
        for (int k = begin; k < end; ++k) {
            sum += values[k];
        }
    }
    return sum;
}

int rows_range_for(Rows const &rows) {
    int sum = 0;
    for (auto const &row : rows) {
        for (int value : row) {
            sum += value;
        }
    }
    return sum;
}

int rows_index(Rows const &rows) {
    int sum = 0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        for (int value : rows[i]) {
            sum += value;
        }
    }
    return sum;
}

int rows_two_indices(Rows const &rows) {
    int sum = 0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        for (std::size_t j = 0; j < rows[i].size(); ++j) {
            sum += rows[i][j];
        }
    }
    return sum;
}

int rows_iterator(Rows const &rows) {
    int sum = 0;
    for (auto it = rows.begin(); it != rows.end(); ++it) {
        for (int value : *it) {
            sum += value;
        }
    }
    return sum;
}

int rows_for_each(Rows const &rows) {
    int sum = 0;
    std::for_each(rows.begin(), rows.end(), [&](Row const &row) {
        for (int value : row) {
            sum += value;
        }
    });
    return sum;
}

int rows_accumulate(Rows const &rows) {
    int sum = 0;
    for (auto const &row : rows) {
        sum += std::accumulate(row.begin(), row.end(), 0);
    }
    return sum;
}

int sum_of(Row const &row) {
    int sum = 0;
    for (int value : row) {
        sum += value;
    }
    return sum;
}

int rows_function(Rows const &rows) {
    int sum = 0;
    for (auto const &row : rows) {
        sum += sum_of(row);
    }
    return sum;
}

int rows_function_by_index(Rows const &rows) {
    int sum = 0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        sum += sum_of(rows[i]);
    }
    return sum;
}

int rows_named(Rows const &rows) {
    int sum = 0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        auto const &row = rows[i];
        for (int value : row) {
            sum += value;
        }
    }
    return sum;
}

int rows_join(Rows const &rows) {
    int sum = 0;
    for (int value : rows | std::views::join) {
        sum += value;
    }
    return sum;
}
} // namespace ex
