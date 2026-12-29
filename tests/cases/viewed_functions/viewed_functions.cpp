// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A view calls its function when something goes through it, once for each element. Where the view is written in what
// goes through it, the function counts there. Otherwise the result has to say that it is not counted.
//
// `square` is quadratic in the row that it is given. Over all rows, that is at most the longest one times all numbers,
// as in a loop. The size of the view itself has a name of its own.
// CHECK: ex::by_loop O(count(rows) + max(rows)*total(rows)) complete
// CHECK: ex::collects O(count(rows | views::transform(...)) + max(rows)*total(rows)) complete
// CHECK: ex::collects_call O(count(views::transform(...)) + max(rows)*total(rows)) complete
// CHECK: ex::walks O(count(rows | views::transform(...)) + max(rows)*total(rows)) complete
// CHECK: ex::in_template O(count(rows | views::transform(...)) + max(rows)*total(rows)) complete
// what else the constructor does is not known
// CHECK: ex::fills O(max(rows)*total(rows)) incomplete
// the second function runs once for each number that the first one returns
//
// CHECK: ex::two O(count(r | v::transform(...))*count(w) + count(r | v::transform(...) | v::transform(...))) complete
//
// a function with a name, of which the size is not worked out: see the README
// CHECK: ex::walks_named O(count(rows)*unknown(ex::square) + count(rows | views::transform(...))) incomplete
//
// It is not known how often something goes through these.
// CHECK: ex::stores_and_walks_twice O(count(view)) incomplete
// CHECK: ex::returns O(1) incomplete
// CHECK: ex::returns_filter O(1) incomplete
// CHECK: ex::given_to_algorithm O(unknown(std::ranges::for_each)) incomplete
// a class of the user, which goes through it for every element of it
// CHECK: ex::makes_pairs O(count(rows | views::transform(...))) incomplete
// `join` reads the same element again for every number in it
// CHECK: ex::behind_join O(count(rows | views::transform(...) | views::join)) incomplete
// control: a constant function is not worth mentioning
// CHECK: ex::returns_cheap O(1) complete
//
// Counted, but there is more. The list can get longer on the way, also under another name.
// CHECK: ex::grows_on_the_way O(count(numbers)*count(w) + count(numbers | views::transform(...))) incomplete
// making a `Sum` adds up the row
// CHECK: ex::converts_rows O(count(rows | views::transform(...))) incomplete
// a default argument adds up `table` for each element, also if the view is only kept
// CHECK: ex::walks_with_default O(count(numbers | views::transform(...))) incomplete
// CHECK: ex::returns_with_default O(1) incomplete
//
// What the function reads can get larger on the way: a later row, or what it refers to, in the loop or in the function
// itself. The sizes are those at the start.
// CHECK: ex::replaces_next_row O(count(big)*count(rows | views::transform(...)) + max(rows)*total(rows)) incomplete
// CHECK: ex::grows_what_is_read O(count(numbers)*count(w) + count(numbers | views::transform(...))) incomplete
// CHECK: ex::grows_in_function O(count(numbers)*count(w) + count(numbers | views::transform(...))) incomplete
// control: reading the same things, and changing something else
// CHECK: ex::only_reads O(count(rows)*count(w) + count(rows | views::transform(...)) + total(rows)) complete
// Gap: other names for the same rows are not followed. All rows but the first one can be as large as `big`.
// XFAIL: ex::replaces_other_name O(count(big)^2*count(rows) + max(rows)*total(rows) + count(rows | v::transform(...)))
//
// Two instances of a template share the function, but only one of them goes through the view.
// CHECK: ex::makes<std::vector<int>> O(count(rows)*unknown(ex::sum)) incomplete
// CHECK: ex::makes<ex::Unread> O(1) incomplete
//
// Gap: the view is taken for a part that belongs to `factor`, because the function in it uses that. It is walked as a
// whole for each. As long as that is so, the result must at least be incomplete.
// XFAIL: ex::uses_outer_variable O(count(rows | views::transform(...))*count(w) + count(w)*total(rows))
// CHECK: ex::uses_outer_variable O(count(w)*total(rows) + total(rows | views::transform(...))) incomplete

#include <algorithm>
#include <cstddef>
#include <list>
#include <ranges>
#include <vector>

namespace ex {
using Row = std::vector<int>;
using Rows = std::vector<Row>;

int square(Row const &row) {
    int result = 0;
    for (int const a : row) {
        for (int const b : row) {
            result += a * b;
        }
    }
    return result;
}
int sum(Row const &row) {
    int result = 0;
    for (int const x : row) {
        result += x;
    }
    return result;
}

Row by_loop(Rows const &rows) {
    Row result;
    for (Row const &row : rows) {
        result.push_back(square(row));
    }
    return result;
}
Row collects(Rows const &rows) {
    return rows | std::views::transform([](Row const &row) { return square(row); }) | std::ranges::to<std::vector>();
}
Row collects_call(Rows const &rows) {
    return std::ranges::to<std::vector>(std::views::transform(rows, [](Row const &row) { return square(row); }));
}
int walks(Rows const &rows) {
    int result = 0;
    for (int const x : rows | std::views::transform([](Row const &row) { return square(row); })) {
        result += x;
    }
    return result;
}
template <class T> Row in_template(T const &rows) {
    return rows | std::views::transform([](auto const &row) { return square(row); }) | std::ranges::to<std::vector>();
}
Row uses_template(Rows const &rows) { return in_template(rows); }
Row fills(Rows const &rows) {
    return Row(std::from_range, rows | std::views::transform([](Row const &row) { return square(row); }));
}
int two(Rows const &r, Row const &w) {
    namespace v = std::views;
    int result = 0;
    for (int const x : r | v::transform([](Row const &row) { return row[0]; }) |
                           v::transform([&w](int first) { return first * sum(w); })) {
        result += x;
    }
    return result;
}
int walks_named(Rows const &rows) {
    int result = 0;
    for (int const x : rows | std::views::transform(square)) {
        result += x;
    }
    return result;
}

int stores_and_walks_twice(Rows const &rows) {
    auto const view = rows | std::views::transform([](Row const &row) { return square(row); });
    int result = 0;
    for (int const x : view) {
        result += x;
    }
    for (int const x : view) {
        result -= x;
    }
    return result;
}
auto returns(Rows const &rows) {
    return rows | std::views::transform([](Row const &row) { return square(row); });
}
auto returns_filter(Rows const &rows) {
    return rows | std::views::filter([](Row const &row) { return square(row) > 0; });
}
auto returns_cheap(Rows const &rows) {
    return rows | std::views::transform([](Row const &row) { return row[0]; });
}
int given_to_algorithm(Rows const &rows) {
    int result = 0;
    std::ranges::for_each(rows | std::views::transform([](Row const &row) { return square(row); }),
                          [&result](int x) { result += x; });
    return result;
}
struct Pairs {
    template <std::ranges::range Range> explicit Pairs(Range &&range) {
        for (int const a : range) {
            for (int const b : range) {
                product += a * b;
            }
        }
    }
    int product = 0;
};
Pairs makes_pairs(Rows const &rows) {
    return rows | std::views::transform([](Row const &row) { return square(row); }) | std::ranges::to<Pairs>();
}
int behind_join(Rows const &rows) {
    int result = 0;
    for (int const x : rows | std::views::transform([](Row const &row) -> Row const & {
                           square(row);
                           return row;
                       }) | std::views::join) {
        result += x;
    }
    return result;
}

int grows_on_the_way(std::list<int> &numbers, Row const &w) {
    auto &same = numbers;
    int result = 0;
    for (int const x : numbers | std::views::transform([&w](int number) { return number + sum(w); })) {
        result += x;
        if (result < 1000) {
            same.push_back(x);
        }
    }
    return result;
}
struct Sum {
    Sum(Row const &row) : value{sum(row)} {}
    int value;
};
Row converts_rows(Rows const &rows) {
    return rows | std::views::transform([](Sum const &all) { return all.value; }) | std::ranges::to<std::vector>();
}
Row const table;
int walks_with_default(Row const &numbers) {
    int result = 0;
    for (int const x :
         numbers | std::views::transform([](int number, int start = sum(table)) { return start + number; })) {
        result += x;
    }
    return result;
}
auto returns_with_default(Row const &numbers) {
    return numbers | std::views::transform([](int number, int start = sum(table)) { return start + number; });
}
int replaces_next_row(Rows &rows, Row const &big) {
    std::size_t next = 0;
    int result = 0;
    for (int const x : rows | std::views::transform([](Row const &row) { return square(row); })) {
        result += x;
        if (++next < rows.size()) {
            rows[next] = big;
        }
    }
    return result;
}
int replaces_other_name(Rows &rows, Row const &big) {
    namespace v = std::views;
    auto &same = rows;
    std::size_t next = 0;
    int result = 0;
    for (int const x : rows | v::transform([](Row const &row) { return square(row); })) {
        result += x;
        if (++next < rows.size()) {
            same[next] = big;
        }
    }
    return result;
}
int grows_what_is_read(Row const &numbers, Row &w) {
    int result = 0;
    for (int const x : numbers | std::views::transform([&w](int number) { return number + sum(w); })) {
        result += x;
        w.push_back(x);
    }
    return result;
}
Row grows_in_function(Row const &numbers, Row &w) {
    return numbers | std::views::transform([&w](int number) {
               w.push_back(number);
               return sum(w);
           }) |
           std::ranges::to<std::vector>();
}
Row only_reads(Rows &rows, Row &w) {
    Row result;
    for (int const x : rows | std::views::transform([&w](Row const &row) { return sum(row) + sum(w); })) {
        result.push_back(x + rows[0][0] + w[0]);
    }
    return result;
}
struct Unread {
    template <std::ranges::range Range> Unread(std::from_range_t /*tag*/, Range && /*range*/) {}
};
template <class T> T makes(Rows const &rows) { return T(std::from_range, rows | std::views::transform(sum)); }
Row makes_row(Rows const &rows) { return makes<Row>(rows); }
Unread makes_unread(Rows const &rows) { return makes<Unread>(rows); }
int uses_outer_variable(Rows const &rows, Row const &w) {
    int result = 0;
    for (int const factor : w) {
        for (int const x : rows | std::views::transform([factor](Row const &row) { return factor * sum(row); })) {
            result += x;
        }
    }
    return result;
}
} // namespace ex
