// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Runs every function at growing sizes and prints a line of JSON for each run: the sizes of the input and the steps.
//
// The case is included as it is. The compiler adds the counting, see CMakeLists.txt, also to the templates of the
// standard library that the case uses. Compiled code of a library, such as memmove, is not counted.
//
// Everything is in one file on purpose: with a second one, the linker could take an instance of a template from there,
// which does not count.

#include "../cases/loop_spellings/loop_spellings.cpp"

#include <cstdint>
#include <functional>
#include <print>
#include <string_view>
#include <utility>

namespace {
std::uint64_t steps = 0;
} // namespace

extern "C" [[clang::no_sanitize("coverage")]] void __sanitizer_cov_trace_pc() { ++steps; }

namespace {
// A control for the comparison: `rows + entries` is too low for this one, because the first row moves along with the
// loop. It is not in the case.
int swaps_next(ex::Rows &rows) {
    int sum = 0;
    std::size_t next = 1;
    for (auto &row : rows) {
        for (int value : row) {
            sum += value;
        }
        if (next < rows.size()) {
            std::swap(rows[next - 1], rows[next]);
        }
        ++next;
    }
    return sum;
}

// the same rows in both forms; every value is 1, so that a sum is the number of entries that were visited
struct Input {
    ex::Rows rows;
    std::vector<int> offsets{0};
    std::vector<int> values;

    int n() const { return static_cast<int>(rows.size()); }
};

// The first row is the longest, and the others have the same size.
Input makeInput(std::size_t rows, std::size_t first, std::size_t other) {
    Input input;
    for (std::size_t i = 0; i < rows; ++i) {
        input.rows.emplace_back(i == 0 ? first : other, 1);
        input.values.insert(input.values.end(), input.rows.back().begin(), input.rows.back().end());
        input.offsets.push_back(static_cast<int>(input.values.size()));
    }
    return input;
}

struct Function {
    std::string_view name;
    std::function<int(Input &)> run;
};

Function onOffsets(std::string_view name, int (*f)(std::vector<int> const &, std::vector<int> const &, int)) {
    return {name, [f](Input &in) { return f(in.offsets, in.values, in.n()); }};
}

Function onRows(std::string_view name, int (*f)(ex::Rows const &)) {
    return {name, [f](Input &in) { return f(in.rows); }};
}

void measure(Function const &function, std::string_view shape, Input input) {
    auto const rows = input.rows.size();
    auto const entries = input.values.size();
    auto const longest = input.rows.front().size();
    steps = 0;
    int const sum = function.run(input);
    auto const counted = steps;
    std::println(R"({{"function": "{}", "shape": "{}", "rows": {}, "entries": {}, "longest": {}, "sum": {}, )"
                 R"("steps": {}}})",
                 function.name, shape, rows, entries, longest, sum, counted);
}
} // namespace

int main() {
    std::vector<Function> const functions{
        onOffsets("ex::offsets_direct", ex::offsets_direct),
        onOffsets("ex::offsets_shifted", ex::offsets_shifted),
        onOffsets("ex::offsets_running", ex::offsets_running),
        onOffsets("ex::offsets_at", ex::offsets_at),
        onOffsets("ex::offsets_iota", ex::offsets_iota),
        onOffsets("ex::offsets_subspan", ex::offsets_subspan),
        onOffsets("ex::offsets_in_locals", ex::offsets_in_locals),
        onOffsets("ex::offsets_while", ex::offsets_while),
        onOffsets("ex::offsets_pointer", ex::offsets_pointer),
        onOffsets("ex::offsets_accumulate", ex::offsets_accumulate),
        {"ex::offsets_pairwise", [](Input &in) { return ex::offsets_pairwise(in.offsets, in.values); }},
        onRows("ex::rows_range_for", ex::rows_range_for),
        onRows("ex::rows_index", ex::rows_index),
        onRows("ex::rows_two_indices", ex::rows_two_indices),
        onRows("ex::rows_iterator", ex::rows_iterator),
        onRows("ex::rows_for_each", ex::rows_for_each),
        onRows("ex::rows_accumulate", ex::rows_accumulate),
        {"ex::sum_of", [](Input &in) { return ex::sum_of(in.rows.front()); }},
        onRows("ex::rows_function", ex::rows_function),
        onRows("ex::rows_function_by_index", ex::rows_function_by_index),
        onRows("ex::rows_named", ex::rows_named),
        onRows("ex::rows_join", ex::rows_join),
        {"swaps_next", [](Input &in) { return swaps_next(in.rows); }},
    };
    // many sizes over a large factor, so that also a missing logarithm is visible
    for (auto const &function : functions) {
        for (std::size_t size = 32; size <= 4096; size *= 2) {
            measure(function, "many rows", makeInput(size, 4, 0));         // the cost per row
            measure(function, "long rows", makeInput(4, size, size));      // the cost per entry
            measure(function, "long first row", makeInput(size, size, 0)); // a long row that is walked more than once
        }
        // All entries against the longest row: only from here on, their ratio grows. Smaller, because the input grows
        // with size^2
        for (std::size_t size = 32; size <= 1024; size *= 2) {
            measure(function, "many long rows", makeInput(size, size, size));
        }
        // the number of rows and their length grow at different speeds, so that the square of one is not all entries
        for (std::size_t size = 4; size <= 64; size *= 2) {
            measure(function, "more rows than long", makeInput(size * size, size, size));
            measure(function, "longer than many rows", makeInput(size, size * size, size * size));
        }
    }
}
