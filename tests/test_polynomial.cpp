// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

import csa.polynomial;

namespace {
int failures = 0;

void check(std::string const &actual, std::string const &expected, char const *what) {
    if (actual != expected) {
        ++failures;
        std::cerr << "FAIL " << what << ": expected '" << expected << "', got '" << actual << "'\n";
    }
}
} // namespace

int main() {
    using csa::Poly;
    auto const n = Poly::symbol("n");
    auto const m = Poly::symbol("m");
    auto const one = Poly::constant(1);

    check(toString(Poly{}), "0", "empty polynomial");
    check(toString(one), "1", "constant");
    check(toString(n + n + one), "2*n + 1", "addition merges equal terms");
    check(toString(n * m), "m*n", "product of symbols");
    check(toString(n * n), "n^2", "powers");
    check(toString((n + one) * (n + one)), "n^2 + 2*n + 1", "expansion");
    check(toString(Poly::constant(0)), "0", "zero is dropped");

    check(bigO(one), "O(1)", "bigO constant");
    check(bigO(n * n + n + one), "O(n^2)", "bigO picks dominant term");
    check(complexityClass(one), "constant", "class constant");
    check(complexityClass(n + one), "linear", "class linear");
    check(complexityClass(n * n), "quadratic", "class quadratic");
    check(complexityClass(n * n * n), "cubic", "class cubic");
    check(complexityClass(n * n * n * n), "polynomial", "class polynomial");

    auto const log_n = Poly::symbol("log(n)");
    check(complexityClass(n * log_n), "linearithmic", "class n log n");
    check(bigO(n * log_n + n), "O(log(n)*n)", "bigO with log");

    std::cout << (failures == 0 ? "all polynomial tests passed\n" : "polynomial tests failed\n");
    return failures == 0 ? 0 : 1;
}
