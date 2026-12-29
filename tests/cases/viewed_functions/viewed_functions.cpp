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
//
// Gap: the view is taken for a part that belongs to `factor`, because the function in it uses that. It is walked as a
// whole for each. As long as that is so, the result must at least be incomplete.
// XFAIL: ex::uses_outer_variable O(count(rows | views::transform(...))*count(w) + count(w)*total(rows))
// CHECK: ex::uses_outer_variable O(count(w)*total(rows) + total(rows | views::transform(...))) incomplete

#include <algorithm>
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
