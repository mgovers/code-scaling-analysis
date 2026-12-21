// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Symbolic polynomials in size variables: the representation of an estimated cost.
module;

#include <algorithm>
#include <cctype>
#include <expected>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

export module csa.polynomial;

namespace csa {
export using Monomial = std::map<std::string, int>; // symbol -> exponent

bool isLog(std::string const &s) { return s.rfind("log(", 0) == 0; }

export struct Poly {
    std::map<Monomial, long> terms;

    static Poly constant(long c) {
        Poly p;
        if (c != 0)
            p.terms[{}] = c;
        return p;
    }
    static Poly symbol(std::string const &s) {
        Poly p;
        p.terms[{{s, 1}}] = 1;
        return p;
    }
    Poly &operator+=(Poly const &o) {
        for (auto const &[m, c] : o.terms)
            terms[m] += c;
        return *this;
    }
    friend Poly operator+(Poly a, Poly const &b) { return a += b; }
    // replace symbols by polynomials (simultaneously); symbols without a replacement are kept
    Poly substitute(std::map<std::string, Poly> const &replacements) const {
        Poly result;
        for (auto const &[m, c] : terms) {
            Poly term = constant(c);
            for (auto const &[sym, e] : m) {
                auto it = replacements.find(sym);
                Poly factor = it != replacements.end() ? it->second : symbol(sym);
                for (int k = 0; k < e; ++k)
                    term = term * factor;
            }
            result += term;
        }
        return result;
    }
    // Replace the product `pattern` by `replacement` wherever it divides a term, as often as it divides it
    // (`(a*b)^2*c` with `a*b -> x` becomes `x^2*c`). A pattern of one symbol is plain substitution of that symbol.
    Poly rewrite(Monomial const &pattern, Poly const &replacement) const {
        if (pattern.empty())
            return *this;
        Poly result;
        for (auto const &[m, c] : terms) {
            int times = -1;
            for (auto const &[sym, e] : pattern) {
                auto it = m.find(sym);
                int fits = it == m.end() ? 0 : it->second / e;
                times = times < 0 ? fits : std::min(times, fits);
            }
            Monomial rest = m;
            for (auto const &[sym, e] : pattern)
                if (times > 0 && (rest[sym] -= times * e) == 0)
                    rest.erase(sym);
            Poly term;
            term.terms[rest] = c;
            for (int k = 0; k < times; ++k)
                term = term * replacement;
            result += term;
        }
        return result;
    }
    friend Poly operator*(Poly const &a, Poly const &b) {
        Poly r;
        for (auto const &[ma, ca] : a.terms)
            for (auto const &[mb, cb] : b.terms) {
                Monomial m = ma;
                for (auto const &[s, e] : mb)
                    m[s] += e;
                r.terms[m] += ca * cb;
            }
        return r;
    }
};

// Parse a polynomial written as the results print it: sums of products of symbols and integers, with `^` powers and
// grouping parentheses, e.g. `n_tree + n_cycle^2` or `2*(a + b)*total(row_indptr_[...])`. A symbol is any text up
// to the next top-level ` `, `+`, `*` or `^`; brackets inside it are kept, so `count(x)` and `indptr[...]` are
// symbols.
export std::expected<Poly, std::string> parsePoly(std::string_view text) {
    std::size_t pos = 0;
    auto skip = [&] {
        while (pos < text.size() && text[pos] == ' ')
            ++pos;
    };
    auto fail = [&](std::string const &what) {
        return std::unexpected(what + " at position " + std::to_string(pos) + " in '" + std::string(text) + "'");
    };
    auto parseSum = [&](this auto &&self) -> std::expected<Poly, std::string> {
        auto parseFactor = [&]() -> std::expected<Poly, std::string> {
            skip();
            Poly base;
            if (pos < text.size() && text[pos] == '(') {
                ++pos;
                auto inner = self();
                if (!inner)
                    return inner;
                skip();
                if (pos >= text.size() || text[pos] != ')')
                    return fail("expected ')'");
                ++pos;
                base = *inner;
            } else if (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos]))) {
                long v = 0;
                while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos])))
                    v = v * 10 + (text[pos++] - '0');
                base = Poly::constant(v);
            } else {
                std::size_t const start = pos;
                int depth = 0;
                for (; pos < text.size(); ++pos) {
                    char const c = text[pos];
                    if (c == '(' || c == '[' || c == '{')
                        ++depth;
                    else if (c == ')' || c == ']' || c == '}') {
                        if (depth == 0)
                            break;
                        --depth;
                    } else if (depth == 0 && (c == ' ' || c == '+' || c == '*' || c == '^'))
                        break;
                }
                if (depth != 0)
                    return fail("unbalanced brackets");
                if (pos == start)
                    return fail("expected a symbol, number or '('");
                base = Poly::symbol(std::string(text.substr(start, pos - start)));
            }
            skip();
            if (pos < text.size() && text[pos] == '^') {
                ++pos;
                skip();
                int e = 0;
                if (pos >= text.size() || !std::isdigit(static_cast<unsigned char>(text[pos])))
                    return fail("expected an exponent");
                while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos])))
                    e = e * 10 + (text[pos++] - '0');
                Poly power = Poly::constant(1);
                for (int k = 0; k < e; ++k)
                    power = power * base;
                base = power;
            }
            return base;
        };
        auto parseProduct = [&]() -> std::expected<Poly, std::string> {
            auto product = parseFactor();
            while (product) {
                skip();
                if (pos >= text.size() || text[pos] != '*')
                    break;
                ++pos;
                auto factor = parseFactor();
                if (!factor)
                    return factor;
                product = *product * *factor;
            }
            return product;
        };
        auto sum = parseProduct();
        while (sum) {
            skip();
            if (pos >= text.size() || text[pos] != '+')
                break;
            ++pos;
            auto term = parseProduct();
            if (!term)
                return term;
            *sum += *term;
        }
        return sum;
    };
    auto result = parseSum();
    skip();
    if (result && pos != text.size())
        return fail("unexpected '" + std::string(1, text[pos]) + "'");
    return result;
}

// Parse a bound hint `<pattern>=<expression>`: the pattern is a product of symbols (as the results print them), the
// expression any polynomial. The pattern is split from the expression at the first `=` outside brackets.
export std::expected<std::pair<Monomial, Poly>, std::string> parseBound(std::string_view text) {
    int depth = 0;
    std::size_t eq = std::string_view::npos;
    for (std::size_t i = 0; i < text.size() && eq == std::string_view::npos; ++i) {
        char const c = text[i];
        depth += (c == '(' || c == '[' || c == '{') - (c == ')' || c == ']' || c == '}');
        if (c == '=' && depth == 0)
            eq = i;
    }
    if (eq == std::string_view::npos)
        return std::unexpected("expected <pattern>=<expression> in '" + std::string(text) + "'");
    auto pattern = parsePoly(text.substr(0, eq));
    if (!pattern)
        return std::unexpected(pattern.error());
    if (pattern->terms.size() != 1 || pattern->terms.begin()->second != 1 || pattern->terms.begin()->first.empty())
        return std::unexpected("the pattern must be a product of symbols in '" + std::string(text) + "'");
    auto bound = parsePoly(text.substr(eq + 1));
    if (!bound)
        return std::unexpected(bound.error());
    return std::pair{pattern->terms.begin()->first, *bound};
}

std::pair<int, int> degrees(Monomial const &m) { // (polynomial degree, log degree)
    int d = 0, l = 0;
    for (auto const &[s, e] : m)
        (isLog(s) ? l : d) += e;
    return {d, l};
}

std::string toString(Monomial const &m) {
    std::string s;
    for (auto const &[sym, e] : m) {
        if (!s.empty())
            s += "*";
        s += sym;
        if (e > 1)
            s += "^" + std::to_string(e);
    }
    return s;
}

std::vector<std::pair<Monomial, long>> sortedTerms(Poly const &p) {
    std::vector<std::pair<Monomial, long>> v(p.terms.begin(), p.terms.end());
    std::erase_if(v, [](auto const &t) { return t.second == 0; });
    std::ranges::stable_sort(v, [](auto const &a, auto const &b) { return degrees(a.first) > degrees(b.first); });
    return v;
}

export std::string toString(Poly const &p) {
    auto v = sortedTerms(p);
    if (v.empty())
        return "0";
    std::string s;
    for (auto const &[m, c] : v) {
        if (!s.empty())
            s += " + ";
        if (m.empty())
            s += std::to_string(c);
        else
            s += (c == 1 ? "" : std::to_string(c) + "*") + toString(m);
    }
    return s;
}

// `a` grows no faster than `b` for all (large) sizes: every symbol of `a` occurs in `b` with at least its exponent
bool dominatedBy(Monomial const &a, Monomial const &b) {
    return std::ranges::all_of(a, [&](auto const &sym) {
        auto it = b.find(sym.first);
        return it != b.end() && it->second >= sym.second;
    });
}

export std::string bigO(Poly const &p) {
    auto v = sortedTerms(p);
    if (v.empty() || v.front().first.empty())
        return "O(1)";
    // every term that no other term dominates: without knowing how the sizes relate, `n_tree + n_cycle^2` cannot be
    // reduced further, while `n^2 + n*m` can drop nothing and `n^2 + n` drops `n`
    std::string s;
    for (auto const &[m, c] : v) {
        if (m.empty() || std::ranges::any_of(v, [&](auto const &o) { return o.first != m && dominatedBy(m, o.first); }))
            continue;
        s += (s.empty() ? "" : " + ") + toString(m);
    }
    return "O(" + s + ")";
}

export std::string complexityClass(Poly const &p) {
    auto v = sortedTerms(p);
    if (v.empty() || v.front().first.empty())
        return "constant";
    auto [d, l] = degrees(v.front().first);
    if (d == 0)
        return "logarithmic";
    if (l > 0)
        return d == 1 ? "linearithmic" : "polynomial*log";
    return d == 1 ? "linear" : d == 2 ? "quadratic" : d == 3 ? "cubic" : "polynomial";
}
} // namespace csa
