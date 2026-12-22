// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A larger test case with classes, templates, lambdas, while loops, nested calls and recursion.
// CHECK: ex::Matrix::at O(1)
// CHECK: ex::Matrix::fill O(cols_*rows_)
// CHECK: ex::Matrix::trace O(rows_)
// CHECK: ex::Matrix::multiply O(cols_*inner_*rows_)
// CHECK: ex::sum_of O(count(values))
// CHECK: ex::sum_of_squares_sorted O(count(values)*log(count(values)))
// CHECK: ex::count_pairs O(count(values)^2)
// CHECK: ex::halve_until_one O(iter@N)
// CHECK: ex::is_even O(depth(is_even))
// CHECK: ex::is_odd O(depth(is_even))
// CHECK: ex::apply_twice O(1)
// CHECK: ex::run_all O(count(values)^2)
// CHECK: ex::transform_lambda O(count(values))
//
// `fib` has no expected answer: it calls itself twice per level, so it is exponential in its depth, and the notation
// has no exponentials. The analysis gives O(depth(fib)), which is too low.

#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>

namespace ex {

class Matrix {
  public:
    Matrix(std::size_t rows, std::size_t cols) : rows_(rows), cols_(cols), data_(rows * cols) {}

    double &at(std::size_t i, std::size_t j) { return data_[i * cols_ + j]; }

    void fill(double value) {
        for (std::size_t i = 0; i < rows_; ++i) {
            for (std::size_t j = 0; j < cols_; ++j) {
                at(i, j) = value;
            }
        }
    }

    double trace() {
        double t = 0.0;
        for (std::size_t i = 0; i < rows_; ++i) {
            t += at(i, i);
        }
        return t;
    }

    void multiply(Matrix &a, Matrix &b) {
        for (std::size_t i = 0; i < rows_; ++i)
            for (std::size_t j = 0; j < cols_; ++j)
                for (std::size_t k = 0; k < inner_; ++k)
                    at(i, j) += a.at(i, k) * b.at(k, j);
    }

  private:
    std::size_t rows_, cols_;
    std::vector<double> data_;
    std::size_t inner_ = 0;
};

int sum_of(std::span<int const> values) {
    int s = 0;
    for (auto v : values)
        s += v;
    return s;
}

int sum_of_squares_sorted(std::vector<int> &values) {
    std::sort(values.begin(), values.end());
    int s = 0;
    for (auto v : values)
        s += v * v;
    return s;
}

int count_pairs(std::span<int const> values) {
    int c = 0;
    for (auto a : values)
        for (auto b : values)
            c += a < b;
    return c;
}

int halve_until_one(int n) {
    int steps = 0;
    while (n > 1) {
        n /= 2;
        ++steps;
    }
    return steps;
}

int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

bool is_odd(int n);
bool is_even(int n) { return n == 0 ? true : is_odd(n - 1); }
bool is_odd(int n) { return n == 0 ? false : is_even(n - 1); }

template <typename T, typename F> T apply_twice(F f, T v) { return f(f(v)); }
int use_apply_twice() {
    return apply_twice([](int x) { return x + 1; }, 1);
}

// composition: the cost of the callee (quadratic) is added
int run_all(std::span<int const> values) { return sum_of(values) + count_pairs(values); }

void transform_lambda(std::vector<int> &values) {
    std::transform(values.begin(), values.end(), values.begin(), [](int x) { return x * 2 + 1; });
}

} // namespace ex
