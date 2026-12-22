// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Which functions of the standard library are known to be constant. What is not is either `unknown`, or left out if
// its body is in a library header: then the result is incomplete.
//
// CHECK: ex::element_access O(n) complete
// CHECK: ex::iterators O(count(v)) complete
// CHECK: ex::ranges_access O(1) complete
// CHECK: ex::casts O(1) complete
// CHECK: ex::arithmetic O(1) complete
// CHECK: ex::c_arithmetic O(1) complete
// CHECK: ex::small_values O(1) complete
// CHECK: ex::empty_optional O(1) complete
// CHECK: ex::complex_numbers O(1) complete
// CHECK: ex::pointers O(1) complete
// CHECK: ex::views O(1) complete
// CHECK: ex::steps O(1) complete
// CHECK: ex::builtins O(1) complete
// CHECK: ex::appends O(n) complete
// CHECK: ex::moves O(1) complete
// CHECK: ex::walks_map O(count(m)) complete
// CHECK: ex::algorithm O(count(v)*log(count(v))) complete
// CHECK: ex::counts_objects O(count(v)) complete
// CHECK: ex::counts_time O(1) complete
// CHECK: ex::copies_fixed_size O(1) complete
// CHECK: ex::runs_in_compiler O(count(views::iota(...))) complete
// CHECK: ex::walks_two O(count(views::zip(...))) complete
//
// These look alike, but are not constant: for each there is a size that the result does not show.
// CHECK: ex::copies O(1) incomplete
// CHECK: ex::copies_strings O(count(v)) incomplete
// CHECK: ex::resizes O(1) incomplete
// CHECK: ex::compares O(1) incomplete
// CHECK: ex::steps_list O(1) incomplete
// CHECK: ex::length_of_text O(1) incomplete
// CHECK: ex::map_element O(1) incomplete
// CHECK: ex::destroys_elements O(1) incomplete
// CHECK: ex::sorts_strings O(count(v)*log(count(v))) incomplete
// CHECK: ex::optional_of_size O(1) incomplete
// CHECK: ex::optional_in_place O(1) incomplete
// CHECK: ex::optional_converted O(1) incomplete
// CHECK: ex::filters O(count(v | views::filter(...)) + unknown(std::ranges::views::filter)) incomplete
//
// The same names, but not in the standard library.
// CHECK: ex::own_size O(unknown(ex::Own::size)) incomplete
// CHECK: ex::own_begin O(unknown(ex::Own::begin)) incomplete
// CHECK: ex::own_move O(unknown(ex::move)) incomplete
// CHECK: ex::own_minimum O(unknown(ex::min)) incomplete
//
// memory that is copied or read up to its end, by functions that are only declared
// CHECK: ex::c_copy O(unknown(memcpy)) incomplete
// CHECK: ex::builtin_copy O(unknown(__builtin_memcpy)) incomplete
//
// A caller is as incomplete as what it calls, and so is a loop or recursion that is not understood.
// CHECK: ex::calls_copies O(1) incomplete
// CHECK: ex::unknown_loop O(iter@N) incomplete
// CHECK: ex::recursive O(depth(recursive)) incomplete
// a template that is not instantiated: `+` can be anything
// CHECK: ex::never_used O(1) incomplete

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace ex {
int element_access(std::vector<int> const &v, std::array<int, 3> const &a, std::string const &s, int n) {
    int sum = v.front() + v.back() + a[1] + s[0] + static_cast<int>(v.size() + s.length());
    for (int i = 0; i < n; ++i) {
        sum += v[i] + v.at(i) + (v.empty() ? 1 : 0);
    }
    return sum;
}
int iterators(std::vector<int> const &v) {
    int sum = 0;
    for (int x : v) {
        sum += x;
    }
    auto it = v.begin();
    ++it;
    return it != v.end() ? sum + *it : sum;
}
bool ranges_access(std::vector<int> const &v) {
    return std::ranges::begin(v) == std::ranges::end(v) || std::ranges::size(v) == std::size(v) || std::empty(v);
}
int const &casts(int &x) {
    int &&moved = std::move(x);
    return std::as_const(std::forward<int &>(moved));
}
double arithmetic(double x, int n) { return std::sqrt(x) + std::pow(x, 2.0) + std::abs(n) + std::hypot(x, x); }
double c_arithmetic(double x) { return ::fabs(x) + ::exp(x) + ::abs(3); }
int small_values(int a, int b) {
    std::pair<int, double> p{a, 1.0};
    auto t = std::make_tuple(a, b);
    std::optional<int> o = std::max(a, b);
    std::swap(a, b);
    return p.first + std::get<0>(t) + *o + std::min({a, b, 3}) + std::clamp(a, 0, b);
}
struct Grid {
    Grid(int n) {
        for (int i = 0; i < n; ++i) {
            sum += i;
        }
    }
    int sum = 0;
};
std::optional<Grid> empty_optional() { return std::nullopt; }
double complex_numbers(std::complex<double> a, std::complex<double> b) {
    a *= b;
    return std::abs(a * b + 1.0) + a.real() + std::real(std::conj(b));
}
int pointers(std::unique_ptr<int> const &p, std::shared_ptr<int> const &q) {
    return p != nullptr && q ? *p + *q.get() : 0;
}
char views(std::string const &s, std::span<int> values) {
    std::string_view view = s;
    return static_cast<char>(view.substr(1)[0] + values.subspan(1)[0]);
}
int steps(std::vector<int> const &v) {
    return *std::next(v.begin(), 2) + static_cast<int>(std::distance(v.begin(), v.end()));
}
int builtins(unsigned x) { return __builtin_popcount(x) + std::countr_zero(x) + (__builtin_expect(x > 1, 1) ? 1 : 0); }
void appends(std::vector<int> &v, int n) {
    for (int i = 0; i < n; ++i) {
        v.push_back(i);
    }
}
std::vector<int> moves(std::vector<int> &v) {
    std::vector<int> result = std::move(v);
    std::vector<int> other;
    std::swap(result, other);
    return other;
}
int walks_map(std::map<int, int> const &m) {
    int sum = 0;
    for (auto const &[key, value] : m) {
        sum += key + value;
    }
    return sum;
}
void algorithm(std::vector<int> &v) {
    std::sort(v.begin(), v.end(), [](int a, int b) { return a > b; });
}
int counts_objects(std::vector<std::string> const &v) {
    return static_cast<int>(std::count_if(v.begin(), v.end(), [](std::string const &s) { return s.empty(); }));
}

long counts_time(std::chrono::seconds time) { return time.count(); }
struct Block {
    int values[4];
};
void copies_fixed_size(Block &to, Block const &from, char *bytes) {
    to = from;
    std::memcpy(bytes, &from, sizeof(Block));
}
consteval int three() { return 3; }
int runs_in_compiler(int n) {
    int sum = 0;
    for (int i : std::views::iota(0, n)) {
        sum += i * three();
    }
    return sum;
}
int walks_two(std::vector<int> const &v, std::vector<int> const &w) {
    int sum = 0;
    for (auto const &[a, b] : std::views::zip(v, w)) {
        sum += a * b;
    }
    return sum;
}

void copies(std::vector<int> const &v) { std::vector<int> copy = v; }
void copies_strings(std::vector<std::string> const &v) {
    for (auto s : v) {
        s.empty();
    }
}
void resizes(std::vector<int> &v, int n) { v.resize(n); }
bool compares(std::vector<int> const &v, std::vector<int> const &w) { return v == w; }
int steps_list(std::list<int> const &v, int n) { return *std::next(v.begin(), n); }
std::size_t length_of_text(char const *text) { return std::string_view{text}.size(); }
int map_element(std::map<int, int> &m) { return m[1]; }
void destroys_elements(std::vector<std::vector<int>> &v) { std::vector<std::vector<int>> gone = std::move(v); }
void sorts_strings(std::vector<std::string> &v) { std::sort(v.begin(), v.end()); }
void optional_of_size(int n) { std::optional<std::vector<double>> work(std::in_place, n); }
void optional_in_place(int n) { std::optional<Grid> grid(std::in_place, n); }
std::optional<Grid> optional_converted(int n) { return n; }
int filters(std::vector<int> const &v) {
    int sum = 0;
    for (int x : v | std::views::filter([](int y) { return y > 0; })) {
        sum += x;
    }
    return sum;
}

struct Own {
    int size() const;
    int const *begin() const;
    int const *end() const { return nullptr; }
};
Own &&move(Own &);
int min(Own const &, int);
int own_size(Own const &own) { return own.size(); }
int own_begin(Own const &own) {
    auto const first = own.begin();
    return *first;
}
void own_move(Own &own) { static_cast<void>(ex::move(own)); }
int own_minimum(Own const &own) { return ex::min(own, 1); }

void c_copy(void *to, void const *from, std::size_t n) { std::memcpy(to, from, n); }
void builtin_copy(void *to, void const *from, std::size_t n) { __builtin_memcpy(to, from, n); }

void calls_copies(std::vector<int> const &v) { copies(v); }
void unknown_loop(bool const volatile &go) {
    while (go) {
    }
}
void recursive(int n) {
    if (n > 0) {
        recursive(n - 1);
    }
}
template <class T> T never_used(T const &a, T const &b) { return a + b; }
} // namespace ex
