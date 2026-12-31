// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A dense LU factorization of a block with a constant size: every range in it has at most `size` numbers. Some start
// at the number of the loop around it, others at a parameter that the function only reads.
//
// CHECK: ex::Factorization<3>::factorize O(1) complete
// CHECK: ex::Factorization<3>::find_biggest O(1) complete
//
// The same start, one kind at a time. A parameter is taken as not negative, like the start of a plain loop.
//
// CHECK: ex::triangle O(1) complete
// CHECK: ex::three_deep O(1) complete
// CHECK: ex::from_parameter O(1) complete
// CHECK: ex::after_parameter O(1) complete
// CHECK: ex::iota_after_parameter O(1) complete
// CHECK: ex::own_iterators O(1) complete
//
// The parameter changes, or something may change it: `r` then starts at about -n
//
// CHECK: ex::lowered O(count(IntRange{...})) complete
// CHECK: ex::lowered_by_reference O(count(IntRange{...})) complete
// CHECK: ex::lowered_in_lambda O(count(IntRange{...})) complete
// CHECK: ex::lowered_in_type O(count(IntRange{...})) complete
// CHECK: ex::lowered_by_macro O(count(IntRange{...})) complete
// CHECK: ex::lowered_by_macro_in_type O(count(IntRange{...})) complete
// CHECK: ex::lowered_in_loop O(count(IntRange{...})) complete
// CHECK: ex::Lowered::Lowered O(count(IntRange{...})) complete
// CHECK: ex::lowered_elsewhere O(count(IntRange{...})) complete
// CHECK: ex::lowered_in_macro_argument O(count(IntRange{...})) complete
//
// The compiler adds calls to a coroutine, and what those cost is not known
//
// clang-format off
// CHECK: ex::lowered_by_coroutine O(count(IntRange{...}) + unknown(__builtin_coro_frame) + unknown(__builtin_coro_free) + unknown(__builtin_coro_size))
// clang-format on
//
// A lambda can change its own copy, here for each element: `r` starts at -n, -2n, -3n and so on. Or it is
// called with -n.
//
// CHECK: ex::lowered_copy O(count(IntRange{...})*count(v)) complete
// CHECK: ex::parameter_of_lambda O(count(IntRange{...})) complete
//
// The outer range starts at -n, or goes through numbers that can be anything
//
// CHECK: ex::below_zero O(count(IntRange{...})^2) complete
// CHECK: ex::from_elements O(count(IntRange{...})*count(starts)) complete
//
// Both ends have to be known: `r` goes from -n to 6, or from p to n
//
// CHECK: ex::minus O(count(IntRange{...})) complete
// CHECK: ex::to_parameter O(count(IntRange{...})) complete
//
// The caller shows that p is not what it is taken for. That is a gap for plain loops too.
//
// XFAIL: ex::calls_below_zero O(n)
//
// These have at most 7 numbers, but it is not looked into why
//
// XFAIL: ex::plus_negative O(1)
// XFAIL: ex::from_local O(1)
// XFAIL: ex::from_counted O(1)
// XFAIL: ex::iota_from_parameter O(1)
// XFAIL: ex::in_plain_loop O(1)
// XFAIL: ex::in_growing_loop O(n)
// XFAIL: ex::returned O(1)

#include <algorithm>
#include <array>
#include <coroutine>
#include <cstdint>
#include <ranges>
#include <utility>
#include <vector>

namespace ex {
struct IntRange : std::ranges::iota_view<std::int64_t, std::int64_t> {
    explicit IntRange(std::int64_t stop) : iota_view{0, stop} {}
    IntRange(std::int64_t start, std::int64_t stop) : iota_view{start, stop} {}
};

template <std::int64_t size> struct Factorization {
    using Matrix = std::array<std::array<double, size>, size>;

    static void factorize(Matrix &matrix) {
        for (std::int64_t const pivot : IntRange{size}) {
            std::int64_t const biggest = find_biggest(matrix, pivot);
            if (matrix[biggest][pivot] == 0.0) {
                for (std::int64_t const remaining : IntRange{pivot, size}) {
                    matrix[remaining][pivot] = 0.0;
                }
                break;
            }
            for (std::int64_t const r : IntRange{pivot + 1, size}) {
                matrix[r][pivot] /= matrix[pivot][pivot];
            }
            for (std::int64_t const c : IntRange{pivot + 1, size}) {
                for (std::int64_t const r : IntRange{size}) {
                    matrix[r][c] -= r > pivot ? matrix[r][pivot] * matrix[pivot][c] : 0.0;
                }
            }
        }
    }

    static std::int64_t find_biggest(Matrix const &matrix, std::int64_t pivot) {
        std::array<double, size> score{};
        auto const fill = [&matrix, &score, pivot]<std::int64_t r>() {
            std::get<r>(score) = r >= pivot ? matrix[r][pivot] : 0.0;
        };
        fill.template operator()<0>();
        fill.template operator()<size - 1>();
        std::int64_t biggest = pivot;
        for (std::int64_t const r : IntRange{pivot + 1, size}) {
            biggest = score[r] > score[biggest] ? r : biggest;
        }
        return biggest;
    }
};
template struct Factorization<3>;

void triangle() {
    for (int const p : IntRange{6}) {
        for ([[maybe_unused]] int const r : IntRange{p + 1, 6}) {
        }
    }
}
void three_deep() {
    for (int const p : IntRange{6}) {
        for (int const q : IntRange{1 + p, 6}) {
            for ([[maybe_unused]] int const r : IntRange{q, 6}) {
            }
        }
    }
}
void from_parameter(int p) {
    for ([[maybe_unused]] int const r : IntRange{p, 6}) {
    }
}
void after_parameter(int p) {
    for ([[maybe_unused]] int const r : IntRange{p + 1, 6}) {
    }
}
void iota_after_parameter(int p) {
    for ([[maybe_unused]] int const r : std::views::iota(p + 1, 6)) {
    }
}
struct Counter {
    int value;
    int operator*() const { return value; }
    Counter &operator++() {
        ++value;
        return *this;
    }
    bool operator!=(Counter const &other) const { return value < other.value; }
};
class Counted {
  public:
    Counted(int first, int last) : first_{first}, last_{last} {}
    Counter begin() const { return {first_}; }
    Counter end() const { return {last_}; }

  private:
    int first_;
    int last_;
};
void own_iterators(int p) {
    for ([[maybe_unused]] int const r : Counted{p + 1, 6}) {
    }
}

void lowered(int p, int n) {
    p -= n;
    for ([[maybe_unused]] int const r : IntRange{p, 6}) {
    }
}
void lowered_by_reference(int p, int n) {
    int &same = p;
    same -= n;
    for ([[maybe_unused]] int const r : IntRange{p, 6}) {
    }
}
void lowered_in_lambda(int p, int n) {
    [&] { p -= n; }();
    for ([[maybe_unused]] int const r : IntRange{p, 6}) {
    }
}
// the size of an array in a cast is computed when the code runs
void lowered_in_type(int p, int n, void *q) {
    (void)(int (*)[(p -= n) + 1]) q;
    for ([[maybe_unused]] int const r : IntRange{p, 6}) {
    }
}
#define LOWER(by) p -= by
void lowered_by_macro(int p, int n) {
    LOWER(n);
    for ([[maybe_unused]] int const r : IntRange{p, 6}) {
    }
}
#define LOWERED (p -= n) + 1
void lowered_by_macro_in_type(int p, int n, void *q) {
    (void)(int (*)[LOWERED])q;
    for ([[maybe_unused]] int const r : IntRange{p, 6}) {
    }
}
void lowered_in_loop(int n, void *q) {
    for (int p : IntRange{6}) {
        (void)(int (*)[(p -= n) + 1]) q;
        for ([[maybe_unused]] int const r : IntRange{p, 6}) {
        }
    }
}
struct Lowered {
    int first;
    Lowered(int p, int n) : first{p -= n} {
        for ([[maybe_unused]] int const r : IntRange{p, 6}) {
        }
    }
};
// the caller can change what it refers to
void lowered_elsewhere(int const &p, int &other, int n) {
    other -= n;
    for ([[maybe_unused]] int const r : IntRange{p, 6}) {
    }
}
// clang-format off
#define WHOLE(start, ...) start (void)(int (*)[(p -= n) + 1]) q; __VA_ARGS__
WHOLE(void lowered_in_macro_argument(int p, int n, void *q) {, for ([[maybe_unused]] int const r : IntRange{p, 6}) {} })
// clang-format on
struct Task {
    struct promise_type {
        Task get_return_object() { return {}; }
        std::suspend_never initial_suspend() { return {}; }
        std::suspend_never final_suspend() noexcept { return {}; }
        void return_void() {}
        void unhandled_exception() {}
    };
};
Task lowered_by_coroutine(int p, int n) {
    p -= n;
    for ([[maybe_unused]] int const r : IntRange{p, 6}) {
    }
    co_return;
}
void lowered_copy(std::vector<int> const &v, int p, int n) {
    std::for_each(v.begin(), v.end(), [p, n](int) mutable {
        p -= n;
        for ([[maybe_unused]] int const r : IntRange{p, 6}) {
        }
    });
}
void parameter_of_lambda(int n) {
    [](int p) {
        for ([[maybe_unused]] int const r : IntRange{p, 6}) {
        }
    }(-n);
}

void below_zero(int n) {
    for (int const p : IntRange{-n, 6}) {
        for ([[maybe_unused]] int const r : IntRange{p, 6}) {
        }
    }
}
void from_elements(std::vector<int> const &starts) {
    for (int const p : starts) {
        for ([[maybe_unused]] int const r : IntRange{p, 6}) {
        }
    }
}

void minus(int p, int n) {
    for ([[maybe_unused]] int const r : IntRange{p - n, 6}) {
    }
}
void plus_negative(int p) {
    for ([[maybe_unused]] int const r : IntRange{p + -1, 6}) {
    }
}
void to_parameter(int p, int n) {
    for ([[maybe_unused]] int const r : IntRange{p, n}) {
    }
}
void calls_below_zero(int n) { from_parameter(-n); }

void from_local(int p) {
    int const start = p + 1;
    for ([[maybe_unused]] int const r : IntRange{start, 6}) {
    }
}
void from_counted(int p) {
    ++p;
    for ([[maybe_unused]] int const r : IntRange{p, 6}) {
    }
}
// `iota` takes p by reference
void iota_from_parameter(int p) {
    for ([[maybe_unused]] int const r : std::views::iota(p, 6)) {
    }
}
void in_plain_loop() {
    for (int p = 0; p < 6; ++p) {
        for ([[maybe_unused]] int const r : IntRange{p + 1, 6}) {
        }
    }
}
void in_growing_loop(int n) {
    for (int const p : Counted{0, n}) {
        for ([[maybe_unused]] int const r : Counted{p, 6}) {
        }
    }
}
int returned(int p) {
    for ([[maybe_unused]] int const r : IntRange{p, 6}) {
    }
    return p;
}
} // namespace ex
