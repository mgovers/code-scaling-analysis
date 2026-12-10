// SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
//
// SPDX-License-Identifier: MPL-2.0

// CHECK: (anonymous namespace)::add_1_in_place O(count(values))
// CHECK: (anonymous namespace)::geq_2 O(1)
//
#include <cstdint>
#include <ranges>
#include <span>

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
    return values | std::ranges::transform(add_1) | std::ranges::to<std::vector>();
}

constexpr auto take_sum(std::ranges::view auto values) { return std::ranges::accumulate(values); }

// to be evaluated as:
// complexity(geq_2) = complexity(operator>=)
// since operator>= is constant, the complexity is constant
// the approximate values (before optimization) can be obtained from the AST
constexpr auto geq_2(int32_t value) { return value >= 2; }
} // namespace

// similar to before: evaluated as linear complexity
int main(int argc, char const **argv) {
    auto values =
        std::span<char const *>(argv, argc) | std::ranges::transform(std::atoi) | std::ranges::to<std::vector>();
    add_in_place(values);
    return geq_2(values | add_1_using_transform | take_sum) ? 0 : 1;
}
