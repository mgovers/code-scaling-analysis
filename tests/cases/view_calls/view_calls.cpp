// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Making a view, or asking a range for its begin, end or size, only is constant if what it does with the range and with
// the function that it was given is. The type alone does not tell: the code of the library is followed to find out.
//
// Making a view stores a reference or a pointer, and the function. It does not go through the range.
// CHECK: ex::makes_transform O(1) complete
// CHECK: ex::makes_filter O(1) complete
// CHECK: ex::makes_from_own_range O(1) complete
// controls: storing the function or the range copies or moves it, which is code of the user
// CHECK: ex::copies_function O(1) incomplete
// CHECK: ex::moves_own_range O(1) incomplete
// CHECK: ex::moves_into_two O(1) incomplete
// composing two adaptors copies the functions in them, also if both have the same type
// CHECK: ex::composes_heavy O(1) incomplete
// CHECK: ex::composes_vectors O(1) incomplete
// CHECK: ex::composes_light O(1) complete
// CHECK: ex::composes_equal_light O(1) complete
// other operators, that only look the same: on numbers, on a fixed number of bits, and on any number of elements
// CHECK: ex::combines_modes O(1) complete
// CHECK: ex::either O(1) complete
// CHECK: ex::either_of_all O(1) incomplete
//
// Reading one element of a `transform` calls the function: a constant one,
// CHECK: ex::calls_cheap O(count(v | views::transform(...))) complete
// CHECK: ex::first_of_cheap O(1) complete
// one with a loop over `w`, and those of which the cost is not known
// CHECK: ex::calls_slow O(count(v)*count(w) + count(v | views::transform(...))) incomplete
// CHECK: ex::first_of_slow O(1) incomplete
// CHECK: ex::calls_declared O(count(v)*unknown(ex::declared) + count(v | views::transform(...))) incomplete
// CHECK: ex::calls_erased O(count(v)*unknown(cref(...)) + count(v | views::transform(...))) incomplete
// also if an algorithm does it
// CHECK: ex::collects_slow O(count(v)*count(w) + count(v | views::transform(...))) incomplete
//
// `begin` of a filter searches for the first element, and `empty` needs `begin`.
// CHECK: ex::begin_of_filter O(1) incomplete
// CHECK: ex::empty_filter O(1) incomplete
// CHECK: ex::goes_through_filter O(count(v | views::filter(...))) incomplete
// `drop` can skip elements of a vector at once, but has to pass those of a list.
// CHECK: ex::begin_of_drop O(1) complete
// CHECK: ex::begin_of_drop_in_list O(1) incomplete
//
// Going on with a `zip` goes on in all of its ranges.
// CHECK: ex::zips_arrays O(count(views::zip(...))) complete
// CHECK: ex::zips_own_range O(count(views::zip(...))) complete
// CHECK: ex::zips_slow_range O(count(views::zip(...))) incomplete
// its `begin` does a binary search
// CHECK: ex::zips_searching_begin O(count(views::zip(...))) incomplete
// it is destroyed with what it holds: the texts in the vector
// CHECK: ex::zips_texts O(count(views::zip(...))) incomplete
//
// The size and the begin of an own range, and what `view_interface` makes of them. `Grid` is constant in all of it.
// `Slow` adds up its size and searches for its begin.
// CHECK: ex::empty_grid O(1) complete
// CHECK: ex::size_of_grid O(1) complete
// CHECK: ex::element_of_grid O(1) complete
// CHECK: ex::front_of_grid O(1) complete
// CHECK: ex::size_of_numbers O(1) complete
// CHECK: ex::empty_slow O(1) incomplete
// CHECK: ex::size_of_slow O(1) incomplete
// CHECK: ex::element_of_slow O(1) incomplete
// CHECK: ex::front_of_slow O(1) incomplete
// one that hides the constant members of its base class, one that can be overridden, and one that is only declared
// CHECK: ex::size_of_hiding O(1) incomplete
// CHECK: ex::size_of_virtual O(1) incomplete
// CHECK: ex::size_of_declared O(1) incomplete
//
// A `subrange` copies its iterators, which is code of the user.
// CHECK: ex::empty_part O(1) complete
// here twice: into the parameters, by the function itself, and from there by the library
// CHECK: ex::empty_part_that_counts O(unknown(ex::Counting::Counting)) incomplete

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <functional>
#include <ios>
#include <list>
#include <ranges>
#include <string>
#include <utility>
#include <valarray>
#include <vector>

namespace ex {
int declared(int);

class Grid : public std::ranges::view_interface<Grid> {
  public:
    Grid() = default;
    int *begin() const { return first_; }
    int *end() const { return last_; }

  private:
    int *first_{};
    int *last_{};
};

// a range that starts at its first positive number
class Slow : public std::ranges::view_interface<Slow> {
  public:
    Slow() = default;
    int *begin() const {
        int *it = first_;
        while (it != last_ && *it <= 0) {
            ++it;
        }
        return it;
    }
    int *end() const { return last_; }
    std::size_t size() const {
        std::size_t result = 0;
        for (int *it = begin(); it != last_; ++it) {
            ++result;
        }
        return result;
    }

  private:
    int *first_{};
    int *last_{};
};

struct Numbers : std::ranges::iota_view<int, int> {
    explicit Numbers(int stop) : std::ranges::iota_view<int, int>{0, stop} {}
};

// its copies and moves add up the numbers
struct Heavy {
    Heavy(Heavy const &other);
    Heavy(Heavy &&other);
    Heavy &operator=(Heavy const &other);
    Heavy &operator=(Heavy &&other);
    int operator()(int x) const { return x; }
    int *begin() const;
    int *end() const;
};

// goes on to the next positive number
struct Searching {
    using value_type = int;
    using difference_type = std::ptrdiff_t;
    int const *at{};
    int const *last{};
    int const &operator*() const { return *at; }
    Searching &operator++() {
        do {
            ++at;
        } while (at != last && *at <= 0);
        return *this;
    }
    Searching operator++(int) {
        Searching const old = *this;
        ++*this;
        return old;
    }
    bool operator==(Searching const &other) const { return at == other.at; }
};
struct Positive {
    Searching first;
    Searching last;
    Searching begin() const { return first; }
    Searching end() const { return last; }
};

// the numbers in sorted ones that are equal to `x`
struct Equal {
    std::vector<int> const *sorted;
    int x;
    auto begin() const { return std::ranges::equal_range(*sorted, x).begin(); }
    auto end() const { return sorted->end(); }
};

struct Hiding : Grid {
    std::vector<int> v;
    std::size_t size() const {
        std::size_t result = 0;
        for (int const x : v) {
            result += x > 0;
        }
        return result;
    }
};
struct Virtual {
    virtual std::size_t size() const { return 0; }
};
struct Declared {
    std::size_t size() const;
};
struct Counting : Searching {
    Counting() = default;
    Counting(Counting const &other);
    Counting &operator=(Counting const &other);
    Counting &operator++();
    Counting operator++(int);
};

auto makes_transform(std::vector<int> const &v) {
    return v | std::views::transform([](int x) { return 2 * x; });
}
auto makes_filter(std::vector<int> const &v) {
    return v | std::views::filter([](int x) { return x > 0; });
}
auto makes_from_own_range(Positive const &p) {
    return p | std::views::transform([](int x) { return 2 * x; });
}
auto copies_function(std::vector<int> const &v, Heavy const &f) { return std::views::transform(v, f); }
auto moves_own_range(Heavy &heavy) {
    return std::move(heavy) | std::views::transform([](int x) { return 2 * x; });
}
auto moves_into_two(Heavy &heavy) {
    return std::move(heavy) | (std::views::transform([](int x) { return 2 * x; }) | std::views::take(2));
}
using HeavyAdaptor = decltype(std::views::transform(std::declval<Heavy const &>()));
auto composes_heavy(HeavyAdaptor const &a) { return a | a; }
struct Shifted {
    std::vector<int> by;
    int operator()(int x) const { return x + by[0]; }
};
using ShiftedAdaptor = decltype(std::views::transform(std::declval<Shifted const &>()));
auto composes_vectors(ShiftedAdaptor const &a) { return a | a; }
auto composes_light() { return std::views::reverse | std::views::take(2); }
auto composes_equal_light() {
    auto const a = std::views::take(2);
    return a | a;
}
std::ios::openmode combines_modes(std::ios::openmode a, std::ios::openmode b) { return a | b; }
std::bitset<9> either(std::bitset<9> const &a, std::bitset<9> const &b) { return a | b; }
std::valarray<int> either_of_all(std::valarray<int> const &a, std::valarray<int> const &b) { return a | b; }

int calls_cheap(std::vector<int> const &v) {
    int sum = 0;
    for (int const x : v | std::views::transform([](int x) { return 2 * x; })) {
        sum += x;
    }
    return sum;
}
int first_of_cheap(std::vector<int> const &v) {
    auto const view = v | std::views::transform([](int x) { return 2 * x; });
    return view[0];
}
int calls_slow(std::vector<int> const &v, std::vector<int> const &w) {
    int sum = 0;
    for (int const x : v | std::views::transform([&w](int x) {
                           for (int const y : w) {
                               x += y;
                           }
                           return x;
                       })) {
        sum += x;
    }
    return sum;
}
int first_of_slow(std::vector<int> const &v, std::vector<int> const &w) {
    auto const view = v | std::views::transform([&w](int x) {
                          for (int const y : w) {
                              x += y;
                          }
                          return x;
                      });
    return view[0];
}
int calls_declared(std::vector<int> const &v) {
    int sum = 0;
    for (int const x : v | std::views::transform(declared)) {
        sum += x;
    }
    return sum;
}
int calls_erased(std::vector<int> const &v, std::function<int(int)> const &f) {
    int sum = 0;
    for (int const x : v | std::views::transform(std::cref(f))) {
        sum += x;
    }
    return sum;
}
std::vector<int> collects_slow(std::vector<int> const &v, std::vector<int> const &w) {
    return v | std::views::transform([&w](int x) {
               for (int const y : w) {
                   x += y;
               }
               return x;
           }) |
           std::ranges::to<std::vector>();
}

int begin_of_filter(std::vector<int> const &v) {
    auto view = v | std::views::filter([](int x) { return x > 0; });
    return *std::ranges::begin(view);
}
bool empty_filter(std::vector<int> const &v) {
    auto view = v | std::views::filter([](int x) { return x > 0; });
    return std::ranges::empty(view);
}
int goes_through_filter(std::vector<int> const &v) {
    int sum = 0;
    for (int const x : v | std::views::filter([](int x) { return x > 0; })) {
        sum += x;
    }
    return sum;
}
int begin_of_drop(std::vector<int> const &v) {
    auto view = v | std::views::drop(3);
    return *std::ranges::begin(view);
}
int begin_of_drop_in_list(std::list<int> const &v, int n) {
    auto view = v | std::views::drop(n);
    return *std::ranges::begin(view);
}

int zips_arrays(std::array<int, 2> const &a) {
    int sum = 0;
    for (auto const &[side, x] : std::views::zip(std::array{1, 2}, a)) {
        sum += side * x;
    }
    return sum;
}
int zips_own_range(std::vector<int> const &v, Grid const &grid) {
    int sum = 0;
    for (auto const &[x, y] : std::views::zip(v, grid)) {
        sum += x * y;
    }
    return sum;
}
int zips_slow_range(std::vector<int> const &v, Positive const &p) {
    int sum = 0;
    for (auto const &[x, y] : std::views::zip(v, p)) {
        sum += x * y;
    }
    return sum;
}
int zips_searching_begin(std::vector<int> const &v, Equal const &equal) {
    int sum = 0;
    for (auto const &[x, y] : std::views::zip(v, equal)) {
        sum += x * y;
    }
    return sum;
}
int zips_texts(std::vector<int> const &v, std::vector<std::string> &texts) {
    int sum = 0;
    for (auto const &[x, text] : std::views::zip(v, std::move(texts))) {
        sum += x;
    }
    return sum;
}

bool empty_grid(Grid const &grid) { return std::ranges::empty(grid); }
std::size_t size_of_grid(Grid const &grid) { return std::ranges::size(grid); }
int element_of_grid(Grid const &grid) { return grid[3]; }
int front_of_grid(Grid const &grid) { return grid.front(); }
int size_of_numbers(Numbers const &numbers) { return static_cast<int>(std::ranges::size(numbers)); }
bool empty_slow(Slow const &slow) { return std::ranges::empty(slow); }
std::size_t size_of_slow(Slow const &slow) { return std::ranges::size(slow); }
int element_of_slow(Slow const &slow) { return slow[3]; }
int front_of_slow(Slow const &slow) { return slow.front(); }
std::size_t size_of_hiding(Hiding const &hiding) { return std::ranges::size(hiding); }
std::size_t size_of_virtual(Virtual const &object) { return std::size(object); }
std::size_t size_of_declared(Declared const &object) { return std::size(object); }
bool empty_part(Searching const &first, Searching const &last) {
    return std::ranges::empty(std::ranges::subrange{first, last});
}
bool empty_part_that_counts(Counting const &first, Counting const &last) {
    return std::ranges::empty(std::ranges::subrange{first, last});
}
} // namespace ex
