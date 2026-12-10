// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Symbolic polynomials in size variables: the representation of an estimated cost.
module;

#include <algorithm>
#include <map>
#include <string>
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

export std::string bigO(Poly const &p) {
    auto v = sortedTerms(p);
    if (v.empty() || v.front().first.empty())
        return "O(1)";
    // all terms of the dominant degree: they are incomparable without knowing how the sizes relate
    std::string s;
    for (auto const &[m, c] : v) {
        if (degrees(m) != degrees(v.front().first))
            break;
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
