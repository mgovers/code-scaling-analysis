// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A view calls its function when something goes through it, once for each element. Where the view is written in what
// goes through it, the function counts there, for the sizes at the start. These can change on the way, so the result is
// only complete if the function is constant. Otherwise it has to say that the function is not counted.
//
// `square` is quadratic in the row that it is given. Over all rows, that is at most the longest one times all numbers,
// as in a loop. The size of the view itself has a name of its own.
// CHECK: ex::by_loop O(count(rows) + max(rows)*total(rows)) complete
// CHECK: ex::collects O(count(rows | views::transform(...)) + max(rows)*total(rows)) incomplete
// CHECK: ex::collects_call O(count(views::transform(...)) + max(rows)*total(rows)) incomplete
// CHECK: ex::walks O(count(rows | views::transform(...)) + max(rows)*total(rows)) incomplete
// CHECK: ex::in_template O(count(rows | views::transform(...)) + max(rows)*total(rows)) incomplete
// CHECK: ex::fills O(max(rows)*total(rows)) incomplete
// the second function runs once for each number that the first one returns
//
// CHECK: ex::two O(count(r | v::transform(...))*count(w) + count(r | v::transform(...) | v::transform(...))) incomplete
//
// a function with a name, of which the size is not worked out: see the README
// CHECK: ex::walks_named O(count(rows)*unknown(ex::square) + count(rows | views::transform(...))) incomplete
// the function makes `w` larger for the next number
// CHECK: ex::grows_on_the_way O(count(numbers)*count(w) + count(numbers | views::transform(...))) incomplete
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
//
// a default argument adds up `table` for each element, also if the view is only kept
// CHECK: ex::walks_with_default O(count(numbers | views::transform(...))) incomplete
// CHECK: ex::returns_with_default O(1) incomplete
//
// controls: a constant function, and one with a constant default argument
// CHECK: ex::returns_cheap O(1) complete
// CHECK: ex::walks_with_constant_default O(count(numbers | views::transform(...))) complete
// and ranges with a call operator, which the view does not call
// CHECK: ex::multiplies O(count(views::zip(...))) complete
// CHECK: ex::copies_elements O(count(views::transform(...))) complete
// and a call operator that is inherited
// CHECK: ex::walks_with_inherited O(count(numbers | views::transform(...))) complete
//
// a default argument that gives the same function to a view: what that costs is not known
// CHECK: ex::returns_with_itself O(1) incomplete
// CHECK: ex::collects_with_itself O(count(numbers | views::transform(...))) incomplete
//
// Two instances of a template share the function, but only one of them goes through the view.
// CHECK: ex::makes<std::vector<int>> O(count(rows)*unknown(ex::sum)) incomplete
// CHECK: ex::makes<ex::Unread> O(1) incomplete
//
// Gap: the view is taken for a part that belongs to `factor`, because the function in it uses that. It is walked as a
// whole for each.
// XFAIL: ex::uses_outer_variable O(count(rows | views::transform(...))*count(w) + count(w)*total(rows))

#include <algorithm>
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

Row grows_on_the_way(Row const &numbers, Row &w) {
    return numbers | std::views::transform([&w](int number) {
               w.push_back(number);
               return sum(w);
           }) |
           std::ranges::to<std::vector>();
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
int walks_with_constant_default(Row const &numbers) {
    int result = 0;
    for (int const x : numbers | std::views::transform([](int number, int start = 1) { return start + number; })) {
        result += x;
    }
    return result;
}
struct Sparse {
    std::vector<double> values;
    Row places;
    double operator()(int place) const {
        for (std::size_t i = 0; i < places.size(); ++i) {
            if (places[i] == place) {
                return values[i];
            }
        }
        return 0;
    }
    auto begin() const { return values.begin(); }
    auto end() const { return values.end(); }
};
double multiplies(Sparse const &a, Sparse const &b) {
    double result = 0;
    for (auto const [x, y] : std::views::zip(a, b)) {
        result += x * y;
    }
    return result;
}
double copies_elements(Sparse const &a) {
    double result = 0;
    for (double const x : std::views::transform(a, [](double value) { return value; })) {
        result += x;
    }
    return result;
}
struct Next {
    int operator()(int number) const { return number + 1; }
};
struct Inheriting : Next {};
int walks_with_inherited(Row const &numbers) {
    int result = 0;
    for (int const x : numbers | std::views::transform(Inheriting{})) {
        result += x;
    }
    return result;
}
struct Itself {
    int operator()(Row const &row) const { return row[0]; }
    int operator()(int number,
                   Row const &all = Rows{} | std::views::transform(Itself{}) | std::ranges::to<std::vector>()) const {
        return number + all[0];
    }
};
auto returns_with_itself(Row const &numbers) { return numbers | std::views::transform(Itself{}); }
Row collects_with_itself(Row const &numbers) {
    return numbers | std::views::transform(Itself{}) | std::ranges::to<std::vector>();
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
