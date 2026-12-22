// SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
//
// SPDX-License-Identifier: MPL-2.0

// CHECK: (anonymous namespace)::add_1_in_place O(count(values))
// CHECK: (anonymous namespace)::geq_2 O(1)
//
// Known gaps: `std::views::transform` and `std::ranges::fold_left` are function objects, and are not understood.
//
// making the view is constant; `to` goes through it once, and it is as long as `values`
// XFAIL: (anonymous namespace)::add_1_using_transform O(count(values | views::transform(...)))
// one addition per element
// XFAIL: (anonymous namespace)::take_sum O(count(values))
// four passes: `to` with a call of `atoi` for each element, `add_1_in_place`, `to` in `add_1_using_transform`, and
// `take_sum`. What `atoi` costs depends on the text. The hints say that the other sizes are all `argc`.
// OPTION: bound=count(span(...) | views::transform(...))=argc
// OPTION: bound=count(add_1_using_transform::values | views::transform(...))=argc
// OPTION: bound=count(views::all(...))=argc
// XFAIL: main O(argc*unknown(atoi) + count(values))
//
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <ranges>
#include <span>
#include <vector>

namespace {
// to be evaluated as:
// complexity(add_1_in_place) = lin_overhead * count(values) + scalar_overhead
// the complexity is linear
// the approximate values (before optimization) can be obtained from the AST
constexpr auto add_1_in_place(std::span<int32_t> values) {
    for (auto &value : values) { // complexity(auto& value : values)
        value += 1;              // complexity(value)
    }
}

// to be evaluated as:
// complexity(add_1_using_transform) = 2 * complexity(operator|<range>) + complexity(transform(add_1)) +
// complexity(to<vector>) since operator| is constant and transform and to<vector> are linear, the complexity is linear
// the approximate values (before optimization) can be obtained from the AST
constexpr auto add_1_using_transform(std::span<int32_t> values) {
    // to be evaluated as
    constexpr auto add_1 = [](int32_t v) { return v + 1; };
    return values | std::views::transform(add_1) | std::ranges::to<std::vector>();
}

constexpr auto take_sum(std::ranges::view auto values) { return std::ranges::fold_left(values, 0, std::plus<>{}); }

// to be evaluated as:
// complexity(geq_2) = complexity(operator>=)
// since operator>= is constant, the complexity is constant
// the approximate values (before optimization) can be obtained from the AST
constexpr auto geq_2(int32_t value) { return value >= 2; }
} // namespace

// similar to before: evaluated as linear complexity, if the arguments are short
int main(int argc, char const **argv) {
    auto values =
        std::span<char const *>(argv, argc) | std::views::transform(std::atoi) | std::ranges::to<std::vector>();
    add_1_in_place(values);
    auto const increased = add_1_using_transform(values);
    return geq_2(take_sum(std::views::all(increased))) ? 0 : 1;
}
