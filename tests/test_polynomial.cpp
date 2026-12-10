// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

#include <doctest/doctest.h>

#include <string>

import csa.polynomial;

TEST_CASE("Polynomial") {
    using csa::Poly;
    auto const n = Poly::symbol("n");
    auto const m = Poly::symbol("m");
    auto const one = Poly::constant(1);
    auto const log_n = Poly::symbol("log(n)");

    SUBCASE("Printing") {
        CHECK(toString(Poly{}) == "0");
        CHECK(toString(Poly::constant(0)) == "0");
        CHECK(toString(one) == "1");
        CHECK(toString(n + n + one) == "2*n + 1");
        CHECK(toString(n * m) == "m*n");
        CHECK(toString(n * n) == "n^2");
        CHECK(toString((n + one) * (n + one)) == "n^2 + 2*n + 1");
    }

    SUBCASE("Dominant term") {
        CHECK(bigO(one) == "O(1)");
        CHECK(bigO(n * n + n + one) == "O(n^2)");
        CHECK(bigO(n * log_n + n) == "O(log(n)*n)");
        CHECK(bigO(n + m + one) == "O(m + n)"); // incomparable terms of the dominant degree
    }

    SUBCASE("Classification") {
        CHECK(complexityClass(one) == "constant");
        CHECK(complexityClass(n + one) == "linear");
        CHECK(complexityClass(n * n) == "quadratic");
        CHECK(complexityClass(n * n * n) == "cubic");
        CHECK(complexityClass(n * n * n * n) == "polynomial");
        CHECK(complexityClass(n * log_n) == "linearithmic");
    }

    SUBCASE("Substitution") {
        auto const k = Poly::symbol("k");
        CHECK(toString((n * n + n).substitute({{"n", k}})) == "k^2 + k");
        CHECK(toString((n * m).substitute({{"n", Poly::constant(3)}})) == "3*m");
        CHECK(toString((n + one).substitute({{"n", n + one}})) == "n + 2"); // simultaneous, not recursive
        CHECK(toString(n.substitute({})) == "n");
    }
}
