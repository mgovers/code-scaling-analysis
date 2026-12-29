// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Input for the command line test: functions that a view keeps, which nothing here calls, and one that is
// called for each row.
#include <ranges>
#include <vector>

int sum(std::vector<int> const &values) {
    int result = 0;
    for (int const value : values) {
        result += value;
    }
    return result;
}

auto sums(std::vector<std::vector<int>> const &rows) {
    return rows | std::views::filter(sum) | std::views::transform([](auto const &row) { return sum(row); });
}

int total(std::vector<std::vector<int>> const &rows) {
    int result = 0;
    for (int const x : rows | std::views::transform([](auto const &row) { return sum(row); })) {
        result += x;
    }
    return result;
}
