// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Overloads and arguments with which a function of the standard library is not constant, although it is for numbers.
// Each result has to say that something is missing: the cost of code that is passed in, or a size.
//
// Functions that compare, or lock, or construct with code that is not from the library:
// CHECK: ex::minimum_by_function O(unknown(std::min)) incomplete
// CHECK: ex::maximum_by_pointer O(unknown(std::max)) incomplete
// CHECK: ex::clamped_by_function O(unknown(std::clamp)) incomplete
// CHECK: ex::empty_pair O(1) incomplete
// CHECK: ex::empty_tuple O(1) incomplete
// CHECK: ex::own_mutex O(1) incomplete
// CHECK: ex::own_mutex_in_unique_lock O(1) incomplete
// CHECK: ex::keeps_exception O(unknown(ex::Problem::Problem)) incomplete
// CHECK: ex::leaves_program O(unknown(exit)) incomplete
//
// Elements that are copied, compared or destroyed, and can have any size:
// CHECK: ex::single_copy O(1) incomplete
// CHECK: ex::single_of_container O(1) incomplete
// CHECK: ex::accumulates_text O(count(v)) incomplete
// CHECK: ex::accumulates_container O(count(v)) incomplete
// CHECK: ex::collects_in_tree O(count(v)) incomplete
// CHECK: ex::clears_texts O(1) incomplete
// CHECK: ex::moves_texts O(1) incomplete
// CHECK: ex::destroys_pointer O(1) incomplete
// CHECK: ex::loads_block O(1) incomplete
// CHECK: ex::swaps_arrays O(1) incomplete
// both texts are copied to make the list; comparing them, and copying the result, is not counted
// CHECK: ex::smallest_text O(count(a) + count(b)) incomplete
// this one says all that there is: the text is copied once
// CHECK: ex::emplaces_text O(count(s)) complete
//
// CHECK: ex::smallest_rank O(1) incomplete
// CHECK: ex::largest_text O(1) incomplete
// CHECK: ex::compares_texts O(1) incomplete
// a list has to be passed to find where the first two elements end
// CHECK: ex::reverse_of_part O(count(views::reverse(...))) incomplete
//
// a list that is not written in the call can have any length
// CHECK: ex::smallest_in_list O(count(numbers)) complete
//
// controls: the same functions with numbers
// CHECK: ex::compares_numbers O(1) complete
// CHECK: ex::empty_values O(1) complete
// CHECK: ex::standard_mutex O(1) complete
// CHECK: ex::single_number O(1) complete
// CHECK: ex::accumulates_numbers O(count(v)) complete
// CHECK: ex::collects O(count(v)) complete
// CHECK: ex::reverse_of_list O(count(l | views::reverse)) complete
// CHECK: ex::reverse_of_vector_part O(count(views::reverse(...))) complete

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <exception>
#include <functional>
#include <initializer_list>
#include <list>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace ex {
bool less(int, int);
int minimum_by_function(int a, int b) { return std::min(a, b, less); }
int maximum_by_pointer(int a, int b, bool (*compare)(int, int)) { return std::max(a, b, compare); }
int clamped_by_function(int a, int b) { return std::clamp(a, 0, b, less); }
struct Table {
    Table();
    int rows;
};
void empty_pair() { std::pair<Table, int> p; }
void empty_tuple() { std::tuple<int, Table> t; }
struct SpinLock {
    void lock();
    void unlock();
};
void own_mutex(SpinLock &mutex) { std::lock_guard<SpinLock> guard{mutex}; }
void own_mutex_in_unique_lock(std::unique_lock<SpinLock> &lock) { lock.unlock(); }
struct Problem {
    Problem(Problem const &);
};
void keeps_exception(Problem const &problem) { std::make_exception_ptr(problem); }
void leaves_program() { std::exit(1); }

using Single = std::ranges::single_view<std::vector<int>>;
void single_copy(Single const &view) { Single copy = view; }
void single_of_container(std::vector<int> const &v) { std::views::single(v); }
std::string accumulates_text(std::vector<char> const &v) { return std::accumulate(v.begin(), v.end(), std::string{}); }
std::vector<int> accumulates_container(std::vector<int> const &v) {
    return std::accumulate(v.begin(), v.end(), std::vector<int>{}, [](std::vector<int> all, int x) {
        all.push_back(x);
        return all;
    });
}
std::set<int> collects_in_tree(std::vector<int> const &v) { return std::ranges::to<std::set<int>>(v); }
std::vector<int> collects(std::vector<int> const &v) { return std::ranges::to<std::vector<int>>(v); }
void emplaces_text(std::vector<std::string> &v, std::string const &s) { v.emplace_back(s); }
void clears_texts(std::vector<std::string> &v) { v.clear(); }
void moves_texts(std::vector<std::string> &v, std::vector<std::string> &w) { v = std::move(w); }
void destroys_pointer(std::unique_ptr<std::vector<std::string>> &p) {
    std::unique_ptr<std::vector<std::string>> q = std::move(p);
}
int loads_block(std::atomic<std::array<int, 64>> const &a) { return a.load()[0]; }
void swaps_arrays(std::array<std::string, 9> &a, std::array<std::string, 9> &b) { std::swap(a, b); }
bool smallest_text(std::string const &a, std::string const &b) { return std::min({a, b}).empty(); }
struct Rank {
    int value;
};
bool operator<(Rank const &a, Rank const &b);
int smallest_rank(Rank const &a, Rank const &b) { return std::min({a, b}).value; }
int smallest_in_list(std::initializer_list<int> numbers) { return std::min(numbers); }
bool largest_text(std::string const &a, std::string const &b) { return std::max(a, b).empty(); }
bool compares_texts(std::string const &a, std::string const &b) { return std::less<>{}(a, b); }
int reverse_of_part(std::list<int> const &l) {
    int sum = 0;
    for (int x : std::views::reverse(std::views::take(l, 2))) {
        sum += x;
    }
    return sum;
}

int compares_numbers(int a, int b) { return std::min(a, b, std::less<>{}) + std::clamp(a, 0, b); }
void empty_values() {
    std::pair<int, double> p;
    std::optional<Table> o;
}
void standard_mutex(std::mutex &mutex) {
    std::lock_guard<std::mutex> guard{mutex};
    std::unique_lock<std::mutex> lock{mutex};
}
void single_number(int x) { std::views::single(x); }
int accumulates_numbers(std::vector<int> const &v) { return std::accumulate(v.begin(), v.end(), 0); }
int reverse_of_list(std::list<int> const &l) {
    int sum = 0;
    for (int x : l | std::views::reverse) {
        sum += x;
    }
    return sum;
}
int reverse_of_vector_part(std::vector<int> const &v) {
    int sum = 0;
    for (int x : std::views::reverse(std::views::take(v, 2))) {
        sum += x;
    }
    return sum;
}
} // namespace ex
