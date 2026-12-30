// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A range of numbers up to a constant has at most that many, also if it starts at a parameter: like the start of any
// loop, that is taken as not negative, unless the function shows that it can be. From a constant -3 to 6 there are 9.
//
// CHECK: ex::from_parameter O(1) complete
// CHECK: ex::from_parameter_iota O(1) complete
// CHECK: ex::from_next O(1) complete
// CHECK: ex::from_next_iota O(1) complete
// CHECK: ex::from_next_iota_view O(1) complete
// CHECK: ex::from_size O(1) complete
// CHECK: ex::from_minus_three O(1) complete
// CHECK: ex::from_local O(1) complete
// CHECK: ex::from_counted O(1) complete
//
// Nested: the inner range starts or ends at the number that the outer loop is at. That one decides how often the inner
// one runs, and where it starts whether that number can be negative.
//
// CHECK: ex::upper_triangle O(1) complete
// CHECK: ex::in_plain_loop O(1) complete
// CHECK: ex::between O(1) complete
// CHECK: ex::for_each_row O(count(IntRange{...})) complete
//
// Here the function shows that the start can be negative: from -n to 6 there are n + 6 numbers. The plain loop is the
// control for that.
//
// CHECK: ex::plain_negated O(n) complete
// CHECK: ex::negated O(count(IntRange{...})) complete
// CHECK: ex::negated_iota O(count(views::iota(...))) complete
// CHECK: ex::difference O(count(IntRange{...})) complete
// CHECK: ex::constant_minus O(count(IntRange{...})) complete
// CHECK: ex::changed_parameter O(count(IntRange{...})) complete
// CHECK: ex::negated_local O(count(IntRange{...})) complete
// CHECK: ex::negated_for_lambda O(count(IntRange{...})) complete
// CHECK: ex::negated_plus O(count(IntRange{...})) complete
// CHECK: ex::changed_by_object O(count(IntRange{...})) complete
//
// A start can also become negative where it is easy to miss: in the initializers of a constructor, by an unsigned
// number that stands for a negative one, by a function that casts a `const` away, or through another name.
//
// CHECK: ex::Initialized::Initialized O(count(IntRange{...})) complete
// CHECK: ex::unsigned_step O(count(IntRange{...})) complete
// CHECK: ex::cast_away O(count(IntRange{...})) complete
// CHECK: ex::by_reference O(count(IntRange{...})) complete
// CHECK: ex::by_parameter O(count(IntRange{...})) complete
// CHECK: ex::by_result O(count(IntRange{...})) complete
// CHECK: ex::in_lambda O(count(IntRange{...})) complete
// CHECK: ex::by_capture O(count(IntRange{...})) complete
// CHECK: ex::kept_between_calls O(count(IntRange{...})) complete
//
// Both loops grow, because the numbers of the outer one start at -n, or are not known to start higher
//
// CHECK: ex::below_zero O(count(IntRange{...})^2) complete
// CHECK: ex::below_zero_plain O(count(IntRange{...})*n) complete
// CHECK: ex::below_zero_reversed O(count(IntRange{...})*count(views::iota(...) | views::reverse)) complete
//
// From anything else, it is not proven that the start is not negative. Here it is about -n each time.
//
// CHECK: ex::negated_member O(count(IntRange{...})) complete
// CHECK: ex::negated_global O(count(IntRange{...})) complete
// CHECK: ex::negated_aligned O(count(IntRange{...})) complete
// CHECK: ex::negated_maximum O(count(IntRange{...})) complete
// CHECK: ex::from_written O(count(IntRange{...})*count(span{...})) complete
//
// This start has no value that is defined, but the tool has to finish
//
// CHECK: ex::from_itself O(count(IntRange{...}))
//
// The same goes for what the function gets from elsewhere, where the answer is too high
//
// XFAIL: ex::from_element O(1)
// XFAIL: ex::from_member O(1)
// XFAIL: ex::for_each_start O(count(starts))
//
// The outer loop counts down from 6, so the inner range never has more than 6 numbers. How often the outer one runs,
// which is n + 6 times, is another gap.
//
// XFAIL: ex::to_falling O(iter@N)
//
// An end that is not constant: the same as ever
//
// CHECK: ex::to_parameter O(count(IntRange{...})) complete
// CHECK: ex::to_parameter_iota O(count(views::iota(...))) complete
// CHECK: ex::to_growing O(count(IntRange{...})*n) complete
//
// `iota` copies its ends, so p is still what it was in the plain loop after it
//
// CHECK: ex::plain_after_iota O(count(views::iota(...))) complete
//
// But the elements that a view goes through can be written: `values[0]` is -n in the plain loop. And the number of a
// range can be changed in the loop, here to -n or a little more. How often the plain loop runs is then not known.
//
// CHECK: ex::plain_after_view O(count(views::take(...)) + values[...]) complete
// CHECK: ex::plain_from_changed O(iter@N) incomplete

#include <algorithm>
#include <cstddef>
#include <functional>
#include <ranges>
#include <span>
#include <vector>

namespace ex {
constexpr int size = 6;

// it also stops if it starts after the end
template <class T> struct Counter {
    T value;
    T operator*() const { return value; }
    Counter &operator++() {
        ++value;
        return *this;
    }
    bool operator!=(Counter const &other) const { return value < other.value; }
};
template <class T> class NumberRange {
  public:
    explicit NumberRange(T last) : first_{0}, last_{last} {}
    NumberRange(T first, T last) : first_{first}, last_{last} {}
    Counter<T> begin() const { return {first_}; }
    Counter<T> end() const { return {last_}; }

  private:
    T first_;
    T last_;
};
using IntRange = NumberRange<int>;
using SizeRange = NumberRange<std::size_t>;

struct Block {
    int start;
};
int lowest = 0;
void set_lowest(int n) { lowest = -n; }
struct Lower {
    int by;
    void operator()(int &number) const { number -= by; }
};

void from_parameter(int p) {
    for ([[maybe_unused]] int const r : IntRange{p, size}) {
    }
}
void from_parameter_iota(int p) {
    for ([[maybe_unused]] int const r : std::views::iota(p, size)) {
    }
}
void from_next(int p) {
    for ([[maybe_unused]] int const r : IntRange{p + 1, size}) {
    }
}
void from_next_iota(int p) {
    for ([[maybe_unused]] int const r : std::views::iota(p + 1, size)) {
    }
}
void from_next_iota_view(int p) {
    for ([[maybe_unused]] int const r : std::ranges::iota_view<int, int>{p + 1, size}) {
    }
}
void from_size(std::size_t p) {
    for ([[maybe_unused]] std::size_t const r : SizeRange{1 + p, std::size_t{6}}) {
    }
}
void from_minus_three() {
    for ([[maybe_unused]] int const r : IntRange{-3, size}) {
    }
}
void from_local(int p) {
    int const previous = p - 1;
    for ([[maybe_unused]] int const r : IntRange{previous, size}) {
    }
}
void from_counted(int p) {
    ++p;
    for ([[maybe_unused]] int const r : IntRange{p, size}) {
    }
}
void upper_triangle() {
    for (int const p : IntRange{size}) {
        for ([[maybe_unused]] int const r : IntRange{p + 1, size}) {
        }
    }
}
void in_plain_loop() {
    for (int p = 0; p < size; ++p) {
        for ([[maybe_unused]] int const r : IntRange{p + 1, size}) {
        }
    }
}
void between(int first) {
    for (int const last : IntRange{first, size}) {
        for ([[maybe_unused]] int const r : IntRange{first, last}) {
        }
    }
}
void for_each_row(int n) {
    for (int const p : IntRange{n}) {
        for ([[maybe_unused]] int const r : IntRange{p + 1, size}) {
        }
    }
}
void plain_negated(int n) {
    for (int r = -n; r < size; ++r) {
    }
}
void negated(int n) {
    for ([[maybe_unused]] int const r : IntRange{-n, size}) {
    }
}
void negated_iota(int n) {
    for ([[maybe_unused]] int const r : std::views::iota(-n, size)) {
    }
}
void difference(int p, int n) {
    for ([[maybe_unused]] int const r : IntRange{p - n, size}) {
    }
}
void constant_minus(int n) {
    for ([[maybe_unused]] int const r : IntRange{5 - n, size}) {
    }
}
void changed_parameter(int p, int n) {
    p -= n;
    for ([[maybe_unused]] int const r : IntRange{p, size}) {
    }
}
void negated_local(int n) {
    int const start = -n;
    for ([[maybe_unused]] int const r : IntRange{start, size}) {
    }
}
void negated_for_lambda(int n) {
    auto const count = [](int p) {
        for ([[maybe_unused]] int const r : IntRange{p, size}) {
        }
    };
    count(-n);
}
void below_zero(int n) {
    for (int const p : IntRange{-n, size}) {
        for ([[maybe_unused]] int const r : IntRange{p, size}) {
        }
    }
}
void below_zero_plain(int n) {
    for (int p = -n; p < size; ++p) {
        for ([[maybe_unused]] int const r : IntRange{p, size}) {
        }
    }
}
void below_zero_reversed(int n) {
    for (int const p : std::views::iota(-n, size) | std::views::reverse) {
        for ([[maybe_unused]] int const r : IntRange{p, size}) {
        }
    }
}
void negated_member(int n) {
    Block const block{-n};
    for ([[maybe_unused]] int const r : IntRange{block.start, size}) {
    }
}
void negated_global(int n) {
    set_lowest(n);
    for ([[maybe_unused]] int const r : IntRange{lowest, size}) {
    }
}
void negated_aligned(int n) {
    for ([[maybe_unused]] int const r : IntRange{-n & ~3, size}) {
    }
}
void negated_plus(int p, int n) {
    for ([[maybe_unused]] int const r : IntRange{-n + p, size}) {
    }
}
void changed_by_object(int p, int n) {
    Lower const lower{n};
    lower(p);
    for ([[maybe_unused]] int const r : IntRange{p, size}) {
    }
}
// the range starts at a pointer, and its first number is -n
void from_written(int *numbers, std::size_t count, int n) {
    numbers[0] = -n;
    for (int const p : std::span{numbers, count}) {
        for ([[maybe_unused]] int const r : IntRange{p, size}) {
        }
    }
}
struct Initialized {
    int first;
    Initialized(int p, int n) : first{p -= n} {
        for ([[maybe_unused]] int const r : IntRange{p, size}) {
        }
    }
};
void unsigned_step(int p, std::vector<int> const &v, std::size_t n) {
    auto const left = v.size() - n;
    p += left;
    for ([[maybe_unused]] int const r : IntRange{p, size}) {
    }
}
void lower(int const &number, int n) { const_cast<int &>(number) -= n; }
void cast_away(int p, int n) {
    lower(p, n);
    for ([[maybe_unused]] int const r : IntRange{p, size}) {
    }
}
void by_reference(int p, int n) {
    int &same = p;
    same -= n;
    for ([[maybe_unused]] int const r : IntRange{p, size}) {
    }
}
// both can be the same number
void by_parameter(int const &p, int &other, int n) {
    other -= n;
    for ([[maybe_unused]] int const r : IntRange{p, size}) {
    }
}
void by_result(int p, int n) {
    int &same = ++p;
    same -= n;
    for ([[maybe_unused]] int const r : IntRange{p, size}) {
    }
}
void in_lambda(int p, int n) {
    [&] { p -= n; }();
    for ([[maybe_unused]] int const r : IntRange{p, size}) {
    }
}
void by_capture(int p, int n) {
    [&same = p, n] { same -= n; }();
    for ([[maybe_unused]] int const r : IntRange{p, size}) {
    }
}
// from the second call on, it is the -n of the call before
void kept_between_calls(int n) {
    static int start = 0;
    struct Setter {
        static void set(int number) { start = -number; }
    };
    for ([[maybe_unused]] int const r : IntRange{start, size}) {
    }
    Setter::set(n);
}
void from_itself() {
    int start = start + 1;
    for ([[maybe_unused]] int const r : IntRange{start, size}) {
    }
}
void to_falling(int p, int n) {
    for (int last = size; last > -n; --last) {
        for ([[maybe_unused]] int const r : IntRange{p, last}) {
        }
    }
}
void to_growing(int p, int n) {
    for (int last = 0; last < n; ++last) {
        for ([[maybe_unused]] int const r : IntRange{p, last}) {
        }
    }
}
void plain_after_view(std::vector<int> values, int n) {
    for (int &value : std::views::take(values, 1)) {
        value = -n;
    }
    for (int r = values[0]; r < size; ++r) {
    }
}
void plain_from_changed(int n) {
    for (int p : IntRange{size}) {
        p -= n;
        for (int r = p; r < size; ++r) {
        }
    }
}
// with this comparison, `max` gives the smaller one
void negated_maximum(int n) {
    for ([[maybe_unused]] int const r : IntRange{std::max(-n, 0, std::greater<>{}), size}) {
    }
}
void from_element(std::vector<int> const &starts, int i) {
    for ([[maybe_unused]] int const r : IntRange{starts[i], size}) {
    }
}
void from_member(Block const &block) {
    for ([[maybe_unused]] int const r : IntRange{block.start, size}) {
    }
}
void for_each_start(std::vector<int> const &starts) {
    for (int const p : starts) {
        for ([[maybe_unused]] int const r : IntRange{p, size}) {
        }
    }
}
void to_parameter(int p, int n) {
    for ([[maybe_unused]] int const r : IntRange{p, n}) {
    }
}
void to_parameter_iota(int p, int n) {
    for ([[maybe_unused]] int const r : std::views::iota(p, n)) {
    }
}
void plain_after_iota(int p, int n) {
    for ([[maybe_unused]] int const r : std::views::iota(p, n)) {
    }
    for (int r = p; r < size; ++r) {
    }
}
} // namespace ex
