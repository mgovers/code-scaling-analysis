// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// An algorithm that sets elements to something of another type converts it each time. For an own class, that calls a
// constructor, an operator or an assignment that can do anything.
//
// CHECK: ex::filled O(count(v)) incomplete
// CHECK: ex::filled_with_pointer O(count(v)) incomplete
// CHECK: ex::replaced O(count(v)) incomplete
// CHECK: ex::replaced_copy O(count(v)) incomplete
// CHECK: ex::generated O(count(v)) incomplete
// CHECK: ex::assigned O(count(v)) incomplete
// CHECK: ex::transformed O(count(v)) incomplete
//
// the other way around: what the function returns is converted to a number or a condition
// CHECK: ex::generated_numbers O(count(v)) incomplete
// CHECK: ex::transformed_numbers O(count(v)) incomplete
// CHECK: ex::added O(count(v)) incomplete
// CHECK: ex::added_elements O(count(v)) incomplete
// CHECK: ex::condition O(count(v)) incomplete
//
// controls: numbers, and elements that are only copied
// CHECK: ex::filled_with_number O(count(v)) complete
// CHECK: ex::filled_with_other_number O(count(v)) complete
// CHECK: ex::filled_with_null O(count(v)) complete
// CHECK: ex::replaced_numbers O(count(v)) complete
// CHECK: ex::generated_points O(count(v)) complete
// CHECK: ex::transformed_points O(count(v)) complete
// CHECK: ex::transformed_to_other_number O(count(v)) complete
// CHECK: ex::added_coordinates O(count(v)) complete
// CHECK: ex::ignored O(count(v)) complete

#include <algorithm>
#include <numeric>
#include <vector>

namespace ex {
void work();
struct Number {
    int x = 0;
    Number() = default;
    Number(int n) : x(n) { work(); }
    operator int() const {
        work();
        return x;
    }
};
struct Handle {
    int x = 0;
    Handle() = default;
    Handle(Handle *) { work(); }
};
struct Assigned {
    int x = 0;
    Assigned &operator=(int n) {
        x = n;
        work();
        return *this;
    }
};
struct Point {
    int x;
    int y;
};
using Numbers = std::vector<Number>;
using Ints = std::vector<int>;

void filled(Numbers &v) { std::fill(v.begin(), v.end(), 3); }
void filled_with_pointer(std::vector<Handle> &v, Handle *p) { std::fill(v.begin(), v.end(), p); }
bool is_zero(Number const &n) { return n.x == 0; }
void replaced(Numbers &v) { std::replace_if(v.begin(), v.end(), is_zero, 1); }
void replaced_copy(Numbers const &v, Numbers &to) { std::replace_copy_if(v.begin(), v.end(), to.begin(), is_zero, 1); }
void generated(Numbers &v) {
    std::generate(v.begin(), v.end(), [] { return 1; });
}
void assigned(std::vector<Assigned> &v) {
    std::generate(v.begin(), v.end(), [] { return 1; });
}
void transformed(Numbers &v) {
    std::transform(v.begin(), v.end(), v.begin(), [](Number const &n) { return n.x; });
}
void generated_numbers(Ints &v, Number const &n) {
    std::generate(v.begin(), v.end(), [&n] { return n; });
}
void transformed_numbers(Ints &v, Number const &n) {
    std::transform(v.begin(), v.end(), v.begin(), [&n](int) { return n; });
}
int added(Ints const &v, Number const &n) {
    return std::accumulate(v.begin(), v.end(), 0, [&n](int, int) { return n; });
}
int added_elements(Numbers const &v) {
    return std::accumulate(v.begin(), v.end(), 0, [](int sum, int x) { return sum + x; });
}
bool condition(Ints const &v, Number const &n) {
    return std::any_of(v.begin(), v.end(), [&n](int) { return n; });
}

void filled_with_number(Ints &v) { std::fill(v.begin(), v.end(), 3); }
void filled_with_other_number(std::vector<double> &v) { std::fill(v.begin(), v.end(), 3); }
void filled_with_null(std::vector<int *> &v) { std::fill(v.begin(), v.end(), nullptr); }
void replaced_numbers(Ints &v) {
    std::replace_if(v.begin(), v.end(), [](int x) { return x < 0; }, 0);
}
void generated_points(std::vector<Point> &v) {
    std::generate(v.begin(), v.end(), [] { return Point{1, 2}; });
}
void transformed_points(std::vector<Point> &v) {
    std::transform(v.begin(), v.end(), v.begin(), [](Point p) { return Point{p.y, p.x}; });
}
void transformed_to_other_number(Ints const &v, std::vector<double> &to) {
    std::transform(v.begin(), v.end(), to.begin(), [](int x) { return x * 0.5; });
}
int added_coordinates(std::vector<Point> const &v) {
    return std::accumulate(v.begin(), v.end(), 0, [](int sum, Point const &p) { return sum + p.x; });
}
void ignored(Ints const &v) {
    std::for_each(v.begin(), v.end(), [](int x) { return Point{x, x}; });
}
} // namespace ex
