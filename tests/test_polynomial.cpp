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
        CHECK(bigO(n * n + m) == "O(n^2 + m)"); // incomparable terms of different degrees: m may exceed n^2
        CHECK(bigO(n * n + n * m + m) == "O(m*n + n^2)");
    }

    SUBCASE("Rewriting a product") {
        auto const x = Poly::symbol("x");
        csa::Monomial const nm{{"m", 1}, {"n", 1}};
        CHECK(toString((n * m * n + m).rewrite(nm, x)) == "n*x + m");
        CHECK(toString((n * m * n * m).rewrite(nm, x)) == "x^2");
        CHECK(toString((n * n).rewrite({{"n", 1}}, m + one)) == "m^2 + 2*m + 1");
        CHECK(toString((n * n * n).rewrite({{"n", 2}}, x)) == "n*x");
    }

    SUBCASE("Parsing") {
        auto parsed = [](char const *text) {
            auto p = csa::parsePoly(text);
            return p ? toString(*p) : "error: " + p.error();
        };
        CHECK(parsed("n") == "n");
        CHECK(parsed("n_tree + n_cycle^2") == "n_cycle^2 + n_tree");
        CHECK(parsed("2*(a + b)*total(row_indptr_[...])") ==
              "2*a*total(row_indptr_[...]) + 2*b*total(row_indptr_[...])");
        CHECK(parsed("max(degree_it->second)") == "max(degree_it->second)");
        CHECK(parsed("(n + 1)^2") == "n^2 + 2*n + 1");
        CHECK(!csa::parsePoly("n +").has_value());
        CHECK(!csa::parsePoly("count(n").has_value());
        CHECK(!csa::parsePoly("(n").has_value());

        auto bound = csa::parseBound("max(indptr[...])*total(indptr[...])=n_tree + n_cycle^2");
        REQUIRE(bound.has_value());
        CHECK(bound->first == csa::Monomial{{"max(indptr[...])", 1}, {"total(indptr[...])", 1}});
        CHECK(toString(bound->second) == "n_cycle^2 + n_tree");
        CHECK(!csa::parseBound("n").has_value());
        CHECK(!csa::parseBound("2*n=m").has_value());
        CHECK(!csa::parseBound("n + m=k").has_value());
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
