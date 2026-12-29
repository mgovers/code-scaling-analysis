// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A loop over rows that changes them by the name of their container. If it swaps the row that it is at with the next
// one, a long first row moves along, and is walked in every iteration: the longest row times the number of rows.
//
// CHECK: ex::swaps_on O(count(row | rv::transform(...))*count(rows)) complete
// CHECK: ex::swaps_plain O(count(row)*count(rows)) complete
// CHECK: ex::swaps_by_iterator_name O(count(*it | rv::transform(...))*count(rows)) complete
// CHECK: ex::swaps_by_index O(count(rows)*count(rows[...] | rv::transform(...))) complete
// CHECK: ex::swaps_numbered O(count(row)*count(rv::enumerate(...))) complete
// CHECK: ex::swaps_piped O(count(row)*count(rows | rv::enumerate)) complete
// CHECK: ex::swaps_in_view O(count(row | rv::transform(...))*count(rows)) complete
// CHECK: ex::Table::swaps_in_member O(count(rows)*count(row)) complete
// CHECK: ex::swaps_in_item O(count(items)*count(item.own)) complete
// CHECK: ex::swaps_in_step O(count(*it)*count(rows)) complete
//
// The same in a plane, by the name of the plane and by that of what it is in. The planes are separate parts, and so
// all rows are together `total(planes)`. Each of them can walk the longest row.
//
// CHECK: ex::swaps_in_plane O(count(planes) + count(row)*total(planes)) complete
// CHECK: ex::swaps_in_planes O(count(planes) + count(row)*total(planes)) complete
//
// Gap: an algorithm that calls a lambda for each row. The container is not known where the lambda is looked at.
//
// XFAIL: ex::swaps_in_lambda O(count(row)*count(rows)) complete
//
// Controls: every row is walked once if the loop only reads the rows, asks for their number, writes to the numbers in
// them, or swaps other rows.
//
// CHECK: ex::reads O(count(rows) + total(rows)) complete
// CHECK: ex::reads_size O(count(rows) + total(rows)) complete
// CHECK: ex::writes_numbers O(count(rows) + total(rows)) complete
// CHECK: ex::writes_numbers_by_iterator O(count(rows) + total(rows)) complete
// CHECK: ex::swaps_others O(count(rows) + total(rows)) complete
// CHECK: ex::writes_in_planes O(count(planes) + total(planes) + total(plane)) complete

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <utility>
#include <vector>

namespace ex {
namespace rv = std::views;
using Row = std::vector<int>;
using Rows = std::vector<Row>;

int swaps_on(Rows &rows) {
    int sum = 0;
    std::size_t i = 0;
    for (Row const &row : rows) {
        for (int const x : row | rv::transform([](int a) { return a + 1; })) {
            sum += x;
        }
        if (i + 1 < rows.size()) {
            std::swap(rows[i], rows[i + 1]);
        }
        ++i;
    }
    return sum;
}
int swaps_plain(Rows &rows) {
    int sum = 0;
    std::size_t i = 0;
    for (Row const &row : rows) {
        for (int const x : row) {
            sum += x;
        }
        if (i + 1 < rows.size()) {
            std::swap(rows[i], rows[i + 1]);
        }
        ++i;
    }
    return sum;
}
int swaps_by_iterator_name(Rows &rows) {
    int sum = 0;
    std::size_t i = 0;
    for (auto it = rows.begin(); it != rows.end(); ++it) {
        for (int const x : *it | rv::transform([](int a) { return a + 1; })) {
            sum += x;
        }
        if (++i < rows.size()) {
            std::swap(rows[i - 1], rows[i]);
        }
    }
    return sum;
}
int swaps_by_index(Rows &rows) {
    int sum = 0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        for (int const x : rows[i] | rv::transform([](int a) { return a + 1; })) {
            sum += x;
        }
        if (i + 1 < rows.size()) {
            std::swap(rows[i], rows[i + 1]);
        }
    }
    return sum;
}
int swaps_numbered(Rows &rows) {
    int sum = 0;
    for (auto const &[i, row] : rv::enumerate(rows)) {
        for (int const x : row) {
            sum += x;
        }
        auto const at = static_cast<std::size_t>(i);
        if (at + 1 < rows.size()) {
            std::swap(rows[at], rows[at + 1]);
        }
    }
    return sum;
}
int swaps_piped(Rows &rows) {
    int sum = 0;
    for (auto const &[i, row] : rows | rv::enumerate) {
        for (int const x : row) {
            sum += x;
        }
        auto const at = static_cast<std::size_t>(i);
        if (at + 1 < rows.size()) {
            std::swap(rows[at], rows[at + 1]);
        }
    }
    return sum;
}
int swaps_in_view(Rows &rows) {
    int sum = 0;
    std::size_t i = 0;
    for (Row const &row : rows) {
        std::size_t seen = 0;
        for (int const x : row | rv::transform([&](int a) {
                               if (++seen == row.size() && i + 1 < rows.size()) {
                                   std::swap(rows[i], rows[i + 1]);
                               }
                               return a;
                           })) {
            sum += x;
        }
        ++i;
    }
    return sum;
}
struct Table {
    Rows rows;
    int swaps_in_member() {
        int sum = 0;
        std::size_t i = 0;
        for (Row const &row : rows) {
            for (int const x : row) {
                sum += x;
            }
            if (++i < rows.size()) {
                std::swap(rows[i - 1], rows[i]);
            }
        }
        return sum;
    }
};
struct Item {
    Row own;
};
int swaps_in_item(std::vector<Item> &items) {
    int sum = 0;
    std::size_t i = 0;
    for (Item const &item : items) {
        for (int const x : item.own) {
            sum += x;
        }
        if (++i < items.size()) {
            std::swap(items[i - 1].own, items[i].own);
        }
    }
    return sum;
}
int swaps_in_step(Rows &rows) {
    int sum = 0;
    std::size_t i = 1;
    for (auto it = rows.begin(); it != rows.end(); ++it, std::swap(rows[i - 1], rows[i % rows.size()]), ++i) {
        for (int const x : *it) {
            sum += x;
        }
    }
    return sum;
}
int swaps_in_plane(std::vector<Rows> &planes) {
    int sum = 0;
    for (Rows &plane : planes) {
        std::size_t i = 0;
        for (Row const &row : plane) {
            for (int const x : row) {
                sum += x;
            }
            if (++i < plane.size()) {
                std::swap(plane[i - 1], plane[i]);
            }
        }
    }
    return sum;
}
int swaps_in_planes(std::vector<Rows> &planes) {
    int sum = 0;
    std::size_t p = 0;
    for (Rows const &plane : planes) {
        std::size_t i = 0;
        for (Row const &row : plane) {
            for (int const x : row) {
                sum += x;
            }
            if (++i < plane.size()) {
                std::swap(planes[p][i - 1], planes[p][i]);
            }
        }
        ++p;
    }
    return sum;
}
int swaps_in_lambda(Rows &rows) {
    int sum = 0;
    std::size_t i = 0;
    std::for_each(rows.begin(), rows.end(), [&](Row const &row) {
        for (int const x : row) {
            sum += x;
        }
        if (++i < rows.size()) {
            std::swap(rows[i - 1], rows[i]);
        }
    });
    return sum;
}

int reads(Rows &rows) {
    int sum = 0;
    for (Row const &row : rows) {
        for (int const x : row) {
            sum += x + rows[0][0];
        }
        sum += rows.back().empty() ? 1 : 0;
    }
    return sum;
}
int reads_size(Rows &rows) {
    int sum = 0;
    for (Row &row : rows) {
        for (int const x : row) {
            sum += x + static_cast<int>(rows.size());
        }
    }
    return sum;
}
void writes_numbers(Rows &rows) {
    std::size_t i = 0;
    for (Row &row : rows) {
        for (std::size_t j = 0; j < row.size(); ++j) {
            row[j] = 0;
            rows[i][j] = 1;
        }
        ++i;
    }
}
void writes_numbers_by_iterator(Rows &rows) {
    std::size_t i = 0;
    for (auto it = rows.begin(); it != rows.end(); ++it) {
        for (int &x : *it) {
            x = 0;
        }
        rows[i][0] = 1;
        ++i;
    }
}
int swaps_others(Rows &rows, Row &first, Row &second) {
    int sum = 0;
    for (Row const &row : rows) {
        for (int const x : row) {
            sum += x;
        }
        std::swap(first, second);
    }
    return sum;
}
void writes_in_planes(std::vector<Rows> &planes) {
    std::size_t p = 0;
    for (Rows &plane : planes) {
        for (Row &row : plane) {
            for (int &x : row) {
                x = 0;
            }
            plane[0][0] = 1;
        }
        planes[p][0][0] = 2;
        ++p;
    }
}
} // namespace ex
