// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

#include <doctest/doctest.h>

#include <initializer_list>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

import csa.polynomial;

namespace {
// a product of symbols, as printed
csa::Monomial product(std::initializer_list<std::pair<char const *, int>> factors) {
    csa::Monomial m;
    for (auto const &[text, exponent] : factors)
        m.emplace(csa::Symbol::parse(text), exponent);
    return m;
}

// replaces the symbol printed as `text` by `value`
auto replace(char const *text, csa::Poly const &value) {
    return [=](csa::Symbol const &s) { return s.text() == text ? std::optional(value) : std::nullopt; };
}
} // namespace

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
        auto const nm = product({{"m", 1}, {"n", 1}});
        CHECK(toString((n * m * n + m).rewrite(nm, x)) == "n*x + m");
        CHECK(toString((n * m * n * m).rewrite(nm, x)) == "x^2");
        CHECK(toString((n * n).rewrite(product({{"n", 1}}), m + one)) == "m^2 + 2*m + 1");
        CHECK(toString((n * n * n).rewrite(product({{"n", 2}}), x)) == "n*x");
    }

    SUBCASE("Two loops with the same line number") {
        auto const loop = [](int place) {
            return Poly::symbol(csa::Symbol{csa::SizeKind::iterations, {.text = "3", .place = csa::PlaceId{place}}});
        };
        Poly const both = n * loop(1) + loop(2);
        CHECK(csa::leadingTerms(both).size() == 2);
        CHECK(both.anonymous().terms == both.terms);
        CHECK(bigO(both.withoutPlaces()) == "O(iter@3*n)");
        CHECK(toString((loop(1) * loop(2)).withoutPlaces()) == "iter@3^2");
        // a hint is about what is printed
        CHECK(toString(both.rewrite(product({{"iter@3", 1}}), m)) == "m*n + m");
        CHECK(toString((loop(1) * loop(2) * loop(2)).rewrite(product({{"iter@3", 2}}), m).withoutPlaces()) ==
              "iter@3*m");
    }

    SUBCASE("Parsing") {
        auto const parsed = [](char const *text) {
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
        CHECK(bound->first == product({{"max(indptr[...])", 1}, {"total(indptr[...])", 1}}));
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

        // the class is that of the known part
        auto const f = Poly::symbol("unknown(f)");
        auto const iterations = Poly::symbol("iter@3");
        CHECK(complexityClass(f) == "constant");
        CHECK(complexityClass(f * f * n + one) == "linear");
        CHECK(complexityClass(iterations * f + n * n) == "quadratic");
        CHECK(complexityClass(logarithm(iterations)) == "constant");
        CHECK(placeholders(n * f + logarithm(iterations) * m) == std::vector<std::string>{"iter@3", "unknown(f)"});
        CHECK(placeholders(n * log_n + one).empty());
    }

    SUBCASE("What is not known") {
        auto const f = Poly::symbol("unknown(ex::operator<<)");
        CHECK(bigO(f + one) == "O(unknown(ex::operator<<))");
        CHECK(bigO(n * f + n + f) == "O(n*unknown(ex::operator<<))"); // it is at least 1
        CHECK(bigO(n * f + n * n) == "O(n*unknown(ex::operator<<) + n^2)");

        // it can be written as text and read again, and filled in
        auto const text = toString(n * f + m);
        CHECK(toString(csa::parsePoly(text).value()) == text);
        for (auto const &[name, hint] : {std::pair{"unknown(ex::operator<<)", "unknown(ex::operator<<)=m^2"},
                                         {"unknown(ex::operator==)", "unknown(ex::operator==)=m^2"},
                                         {"unknown(ex::operator())", "unknown(ex::operator()) = m^2"},
                                         {"unknown(object .* function)", "unknown(object .* function)=m^2"}}) {
            auto const bound = csa::parseBound(hint);
            REQUIRE(bound.has_value());
            auto const result = (n * Poly::symbol(name)).rewrite(bound->first, bound->second);
            CHECK(toString(result) == "m^2*n");
            CHECK(placeholders(result).empty());
        }
    }

    SUBCASE("Substitution") {
        auto const k = Poly::symbol("k");
        CHECK(toString((n * n + n).substitute(replace("n", k))) == "k^2 + k");
        CHECK(toString((n * m).substitute(replace("n", Poly::constant(3)))) == "3*m");
        CHECK(toString((n + one).substitute(replace("n", n + one))) == "n + 2"); // simultaneous, not recursive
        CHECK(toString(n.substitute(replace("m", k))) == "n");
    }
}

TEST_CASE("Symbols") {
    using csa::Name, csa::Symbol, csa::SizeKind;
    csa::VariableId const x{0};
    csa::VariableId const y{1};

    SUBCASE("Printing and parsing") {
        for (auto const &[text, kind] : {std::pair{"n", SizeKind::plain},
                                         {"count(v)", SizeKind::count},
                                         {"total(indptr[...])", SizeKind::total},
                                         {"max(g.rows(...))", SizeKind::max},
                                         {"depth(f)", SizeKind::depth},
                                         {"iter@12", SizeKind::iterations},
                                         {"unknown(ex::f)", SizeKind::unknown},
                                         {"unknown(ex::operator())", SizeKind::unknown},
                                         {"unknown(ex::operator<<)", SizeKind::unknown},
                                         {"unknown(object .* function)", SizeKind::unknown},
                                         // what a function called `unknown` returns, and a variable of that name
                                         {"unknown(...)", SizeKind::plain},
                                         {"unknown(...).size", SizeKind::plain},
                                         {"unknown", SizeKind::plain},
                                         {"count(unknown(...))", SizeKind::count},
                                         {"count(a) - count(b)", SizeKind::plain},
                                         {"counter(v)", SizeKind::plain}}) {
            CAPTURE(text);
            auto const symbol = Symbol::parse(text);
            CHECK(symbol.kind() == kind);
            CHECK(symbol.text() == text);
            CHECK(symbol.logarithm().text() == "log(" + symbol.text() + ")");
            CHECK(Symbol::parse(symbol.logarithm().text()) == symbol.logarithm());
        }
    }

    SUBCASE("Replacing the variable of a name") {
        auto const v = Name::of("v", x);
        auto const text = [&](Name const &name, Name const &root) { return name.withRoot(root).text; };
        Name const member{"v.size_", x, 0, 1};
        Name const arrow{"v->size_", x, 0, 1};
        Name const pointee{"*v", x, 1, 1};
        CHECK(text(v, {"a.b"}) == "a.b");
        CHECK(text(member, Name::of("w", y)) == "w.size_");
        CHECK(text(member, {"*p", y, 1, 1}) == "p->size_");
        CHECK(text(member, {"*this"}) == "size_");
        CHECK(text(arrow, {"this"}) == "size_");
        CHECK(text(arrow, {"&w", y, 1, 1}) == "w.size_");
        CHECK(text(pointee, {"&w", y, 1, 1}) == "w");

        // the result can be replaced again
        auto const inner = arrow.withRoot({"&w.items", y, 1, 1});
        CHECK(inner.text == "w.items.size_");
        CHECK(inner.variable == y);
        CHECK(text(inner, {"model"}) == "model.items.size_");
    }

    SUBCASE("Logarithm of a size") {
        CHECK(toString(csa::logarithm(csa::Poly::constant(8))) == "1");
        CHECK(toString(csa::logarithm(*csa::parsePoly("2*n^2*m + k"))) == "log(k) + log(m) + log(n)");
    }
}

TEST_CASE("Numbers that are too large") {
    using csa::Poly, csa::Symbol, csa::SizeKind;
    constexpr long most = std::numeric_limits<long>::max();  // 2^63 - 1
    constexpr int highest = std::numeric_limits<int>::max(); // 2^31 - 1
    static_assert(most == 9223372036854775807 && highest == 2147483647);
    auto const n = Poly::symbol("n");
    auto const m = Poly::symbol("m");
    auto const times = [](long coefficient, Poly const &p) { return Poly::constant(coefficient) * p; };
    // the product of these factors
    auto const term = [](std::initializer_list<std::pair<char const *, int>> factors) {
        Poly p;
        p.terms[product(factors)] = 1;
        return p;
    };
    auto const parsed = [](char const *text) { return toString(csa::parsePoly(text).value()); };

    SUBCASE("Coefficients") {
        CHECK(toString(times(most - 1, n) + n) == "9223372036854775807*n");
        CHECK(toString(times(most, n) + n) == "9223372036854775807*n");
        // 2^62 - 1 and 2^62
        CHECK(toString(times(2, times(4611686018427387903, n))) == "9223372036854775806*n");
        CHECK(toString(times(2, times(4611686018427387904, n))) == "9223372036854775807*n");
        // 2^64, which is 0 if it wraps
        Poly const wrapped = times(4294967296, times(4294967296, n));
        CHECK(toString(wrapped) == "9223372036854775807*n");
        CHECK(bigO(wrapped + Poly::constant(1)) == "O(n)");
        CHECK(complexityClass(wrapped) == "linear");
        // (2^32*n)^2
        CHECK(toString((n * n).substitute(replace("n", times(4294967296, n)))) == "9223372036854775807*n^2");
        CHECK(toString((n * n).rewrite(product({{"n", 1}}), times(4294967296, m))) == "9223372036854775807*m^2");
    }

    SUBCASE("Exponents") {
        CHECK(toString(term({{"n", highest - 1}}) * n) == "n^2147483647");
        CHECK(toString(term({{"n", highest}}) * n) == "n^2147483647");
        // (2^16)^2 = 2^32
        CHECK(toString(term({{"n", 65536}}).substitute(replace("n", term({{"n", 65536}})))) == "n^2147483647");

        // the degree of a product
        Poly const product = term({{"n", highest}, {"m", 1}});
        CHECK(complexityClass(product) == "polynomial");
        CHECK(!product.isSmall());
        CHECK(toString(product + m) == "m*n^2147483647 + m");
    }

    SUBCASE("A pattern that occurs too often") {
        auto const loop = [](int place) {
            return Symbol{SizeKind::iterations, {.text = "3", .place = csa::PlaceId{place}}};
        };
        Poly both;
        both.terms[{{loop(1), highest}, {loop(2), 1}}] = 1;
        // all that can be counted is replaced, and the rest is kept
        CHECK(toString(both.rewrite(product({{"iter@3", 1}}), m)) == "iter@3*m^2147483647");
    }

    SUBCASE("Parsing") {
        CHECK(parsed("9223372036854775807*n") == "9223372036854775807*n");
        CHECK(parsed("9223372036854775808*n") == "9223372036854775807*n");
        CHECK(parsed("18446744073709551616*n") == "9223372036854775807*n"); // 2^64
        CHECK(parsed("2^62") == "4611686018427387904");
        CHECK(parsed("2^63") == "9223372036854775807");
        CHECK(parsed("2^4294967296") == "9223372036854775807");
        CHECK(parsed("n^0 + 007*m^03") == "7*m^3 + 1");
    }

    SUBCASE("Repeating the body of a loop") {
        csa::LoopId const rows{1};
        Symbol const part{SizeKind::part, {"X"}, rows};
        Symbol const total{SizeKind::total, {"X"}, rows};
        // both terms add up to total(X)
        Poly const body = times(most, Poly::symbol(part)) + Poly::symbol(total);
        CHECK(toString(csa::repeat(n, rows, std::nullopt, body)) == "9223372036854775807*total(X)");
        // all but one of the parts are at most max(X), which is a factor already
        Poly power;
        power.terms[{{part, highest}, {Symbol::parse("max(X)"), highest}}] = 1;
        CHECK(toString(csa::repeat(n, rows, std::nullopt, power)) == "max(X)^2147483647*total(X)");
    }
}

TEST_CASE("Hints that are too large") {
    auto const refused = [](std::string const &text, int position) {
        CAPTURE(text);
        auto const p = csa::parsePoly(text);
        REQUIRE(!p.has_value());
        CHECK(p.error() == "a degree above 32 or more than 256 terms at position " + std::to_string(position) +
                               " in '" + text + "'");
    };

    SUBCASE("Degree") {
        CHECK(toString(csa::parsePoly("n^32 + 1").value()) == "n^32 + 1");
        refused("n^33 + 1", 2);
        refused("n^4294967296", 2); // 2^32, which does not fit in an `int`

        // the degree of the result counts, not the number that is written
        CHECK(toString(csa::parsePoly("((n^2)^4)^4").value()) == "n^32");
        refused("((n^2)^4)^5", 10);
        CHECK(toString(csa::parsePoly("n^16*m^16").value()) == "m^16*n^16");
        refused("n^16*m^17", 5);
    }

    SUBCASE("Terms") {
        // (a + b + 1)^k has (k + 1)*(k + 2)/2 terms: 253 for 21, and 276 for 22
        CHECK(csa::parsePoly("(a + b + 1)^21").value().terms.size() == 253);
        refused("(a + b + 1)^22", 12);
        refused("(a + 1)^4294967296", 8);
        CHECK(csa::parsePoly("(a + b + 1)^21 + x + y + z").value().terms.size() == 256);
        refused("(a + b + 1)^21 + x + y + z + w", 29);
        // 6^3 = 216 and 6^4 = 1296 terms
        CHECK(csa::parsePoly("(a + 1)^5*(b + 1)^5*(c + 1)^5").value().terms.size() == 216);
        refused("(a + 1)^5*(b + 1)^5*(c + 1)^5*(d + 1)^5", 30);
    }

    SUBCASE("Several bounds after each other") {
        auto const [pattern, bound] = csa::parseBound("n=n^32").value();
        auto cost = csa::Poly::symbol("n");
        auto square = cost * cost;
        for (int i = 0; i < 7; ++i) {
            cost = cost.rewrite(pattern, bound);
            square = square.rewrite(pattern, bound);
        }
        // Known gap: the exponents are 2^35 and 2^36, and should not look equal.
        CHECK(toString(cost) == "n^2147483647");
        CHECK(toString(square) == "n^2147483647");
    }

    SUBCASE("Pattern") {
        CHECK(csa::parseBound("n^32=m").value().first == product({{"n", 32}}));
        CHECK(csa::parseBound("n^33=m").error() == "a degree above 32 or more than 256 terms at position 2 in 'n^33'");
        CHECK(csa::parseBound("n=m^33").error() == "a degree above 32 or more than 256 terms at position 2 in 'm^33'");
    }
}

TEST_CASE("Powers") {
    auto const p = csa::Poly::symbol("n") + csa::Poly::constant(1);
    CHECK(toString(p.power(0)) == "1");
    CHECK(toString(p.power(1)) == "n + 1");
    CHECK(toString((csa::Poly::constant(2) * csa::Poly::symbol("n")).power(5)) == "32*n^5");
    CHECK(toString(csa::Poly{}.power(5)) == "0");
    CHECK(toString(p.power(5)) == "n^5 + 5*n^4 + 10*n^3 + 10*n^2 + 5*n + 1");
}

TEST_CASE("Repeating the body of a loop") {
    using csa::Poly, csa::Symbol, csa::SizeKind;
    csa::LoopId const rows{1};
    csa::LoopId const other{2};
    auto const n = Poly::symbol("n");
    auto const one = Poly::constant(1);
    Poly const part = Poly::symbol(Symbol{SizeKind::part, {"X"}, rows});
    auto const repeated = [&](csa::LoopId loop, Poly const &body) { return csa::repeat(n, loop, std::nullopt, body); };

    // the parts add up, whatever else each of them is multiplied by
    CHECK(toString(repeated(rows, part + one)) == "n + total(X)");
    CHECK(toString(repeated(rows, part * Poly::symbol("m"))) == "m*total(X)");
    // P1^2 + P2^2 + ... is at most max(P)*(P1 + P2 + ...)
    CHECK(toString(repeated(rows, part * part)) == "max(X)*total(X)");
    CHECK(toString(repeated(rows, part * Poly::symbol(Symbol{SizeKind::part, {"Y"}, rows}))) == "max(Y)*total(X)");
    // the logarithm of a part does not add up to anything
    CHECK(toString(repeated(rows, logarithm(part))) == "log(max(X))*n");
    CHECK(toString(repeated(rows, part * logarithm(part))) == "log(max(X))*total(X)");

    // another loop repeats all of it, before and after the rows are summed
    CHECK(toString(repeated(rows, repeated(other, part))) == "n*total(X)");
    CHECK(toString(repeated(other, repeated(rows, part))) == "n*total(X)");

    // a loop that itself walks one part per iteration of `other` sums over that part only
    auto const inner = csa::repeat(Poly::symbol(Symbol{SizeKind::part, {"Y"}, other}), rows, other, part + one);
    CHECK(toString(repeated(other, inner)) == "total(X) + total(Y)");
    // twice such a loop inside another: the sum over the part is not itself a part, so max(X) would be too low
    auto const twice = Poly::symbol(Symbol{SizeKind::part, {"Y"}, other}) * inner;
    CHECK(toString(repeated(other, twice)) == "max(Y)*total(X) + max(Y)*total(Y)");
}
