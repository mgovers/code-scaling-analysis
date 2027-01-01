// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Symbolic polynomials in size variables: the representation of an estimated cost.
module;

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <compare>
#include <concepts>
#include <cstddef>
#include <expected>
#include <format>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

export module csa.polynomial;

namespace csa {
// Identities of the variables and loops of one source file. They are handed out by csa.symbols and csa.loops, and say
// nothing about the AST, so a cost can outlive it.
export enum class VariableId : int {};
export enum class LoopId : int {};
// A place in the code. What has no name is called after its line, and this tells two of them with the same line apart.
export enum class PlaceId : int {};

// What a size is the size of: an expression as printed, and the local variable or parameter it starts from
// (`grid` in `grid.nodes`), which can be replaced by something else: an argument, or a longer name.
export struct Name {
    std::string text;
    std::optional<VariableId> variable = std::nullopt;
    // where `variable` is spelled in `text`. Length 0: `text` depends on the variable, but it cannot be replaced
    std::size_t begin = 0;
    std::size_t length = 0;
    // of what is called after its line, or is not known by its name alone
    std::optional<PlaceId> place = std::nullopt;
    // EXPERIMENT: `variable` is an iterator, and this is about any element that it can get to, not the one it is at
    bool isReach = false;
    // EXPERIMENT: this came from such a name, and is only right if nothing that it is about changes in between
    bool isTimed = false;

    auto operator<=>(Name const &) const = default;

    // a variable, spelled `text`
    static Name of(std::string text, VariableId variable) {
        std::size_t const length = text.size();
        return {std::move(text), variable, 0, length};
    }
    bool isJustVariable() const { return variable && length == text.size(); }

    // this name with `root` instead of its variable: `grid.nodes` with `model.grid` is `model.grid.nodes`
    Name withRoot(Name const &root) const {
        std::string prefix = text.substr(0, begin);
        std::string middle = root.text;
        std::string suffix = text.substr(begin + length);
        std::size_t dropped = 0; // characters removed from the start of `middle`
        auto const dropFirst = [&](std::size_t n) {
            middle.erase(0, n);
            dropped += n;
        };
        if (prefix.ends_with('*') && middle.starts_with('&')) { // *&x is x
            prefix.pop_back();
            dropFirst(1);
        } else if (suffix.starts_with("->") && middle == "this") {
            dropFirst(4);
            suffix.erase(0, 2);
        } else if (suffix.starts_with("->") && middle.starts_with('&')) { // (&x)->n is x.n
            dropFirst(1);
            suffix.replace(0, 2, ".");
        } else if (suffix.starts_with('.') && middle == "*this") {
            dropFirst(5);
            suffix.erase(0, 1);
        } else if (suffix.starts_with('.') && middle.starts_with('*')) { // (*p).n is p->n
            dropFirst(1);
            suffix.replace(0, 1, "->");
        }
        Name result{.text = prefix + middle + suffix, .variable = root.variable, .place = place, .isTimed = isTimed};
        if (root.length > 0 && root.begin >= dropped) {
            result.begin = prefix.size() + root.begin - dropped;
            result.length = root.length;
        }
        return result;
    }
};

export enum class SizeKind {
    plain,      // n: the value of an expression
    count,      // count(X): the number of elements of X
    part,       // the size of the part of X that an enclosing loop is at. Leaving that loop turns it into a total
    total,      // total(X): the sum of the sizes of all parts of X
    max,        // max(X): the size of the largest part of X
    depth,      // depth(f): how deep the recursion of f goes
    iterations, // iter@N: how often the loop on line N runs
    unknown,    // unknown(f): what a call of f costs, at least 1 and at most this much each time
};

// what the results call a kind of size
export std::string_view kindName(SizeKind kind) {
    switch (kind) {
    case SizeKind::plain:
        return "plain";
    case SizeKind::count:
        return "count";
    case SizeKind::part: // printed as a total as well
    case SizeKind::total:
        return "total";
    case SizeKind::max:
        return "max";
    case SizeKind::depth:
        return "depth";
    case SizeKind::iterations:
        return "iterations";
    case SizeKind::unknown:
        return "unknown";
    }
    std::unreachable();
}

// whether a size of this kind stands for something that the analysis could not derive
export bool isPlaceholder(SizeKind kind) { return kind == SizeKind::iterations || kind == SizeKind::unknown; }

// A size that a cost depends on, or the logarithm of one.
export class Symbol {
  public:
    // `openOver`: for a part or total, the loop that it still has to be summed over (see repeat)
    Symbol(SizeKind kind, Name name, std::optional<LoopId> openOver = std::nullopt, bool isLog = false)
        : kind_(kind), isLog_(isLog), openOver_(openOver), text_(std::move(name.text)), variable_(name.variable),
          begin_(name.begin), length_(name.length), place_(name.place), isReach_(name.isReach), isTimed_(name.isTimed) {
        text_.insert(0, prefix(kind, isLog));
        text_.append(suffixLength(), ')');
    }

    // the symbol that is printed as `text`
    static Symbol parse(std::string_view text) {
        // `text` is `<function>(...)`
        auto const argumentOf = [&](std::string_view function) -> std::optional<std::string_view> {
            if (!text.starts_with(function) || !text.ends_with(')'))
                return std::nullopt;
            int depth = 0;
            for (std::size_t i = function.size() - 1; i < text.size(); ++i) {
                depth += (text[i] == '(') - (text[i] == ')');
                if (depth == 0 && i + 1 != text.size())
                    return std::nullopt;
            }
            return text.substr(function.size(), text.size() - function.size() - 1);
        };
        if (auto argument = argumentOf("log("))
            return parse(*argument).logarithm();
        for (auto const kind : {SizeKind::count, SizeKind::total, SizeKind::max, SizeKind::depth})
            if (auto argument = argumentOf(prefix(kind, false)))
                return {kind, {std::string(*argument)}};
        // a call to a function of the analyzed code that is called `unknown` is printed as `unknown(...)`
        if (auto argument = argumentOf(prefix(SizeKind::unknown, false)); argument && *argument != "...")
            return {SizeKind::unknown, {std::string(*argument)}};
        if (auto const iter = prefix(SizeKind::iterations, false); text.starts_with(iter))
            return {SizeKind::iterations, {std::string(text.substr(iter.size()))}};
        return {SizeKind::plain, {std::string(text)}};
    }

    std::string const &text() const { return text_; } // as printed
    SizeKind kind() const { return kind_; }
    bool isLog() const { return isLog_; }
    std::optional<LoopId> openOver() const { return openOver_; }
    std::optional<VariableId> variable() const { return variable_; }
    std::optional<PlaceId> place() const { return place_; }
    Name name() const {
        std::size_t const start = prefix(kind_, isLog_).size();
        return {text_.substr(start, text_.size() - start - suffixLength()),
                variable_,
                begin_,
                length_,
                place_,
                isReach_,
                isTimed_};
    }

    // the same symbol, with something else changed
    Symbol as(SizeKind kind, std::optional<LoopId> openOver) const { return {kind, name(), openOver, isLog_}; }
    Symbol withName(Name name) const { return {kind_, std::move(name), openOver_, isLog_}; }
    Symbol logarithm() const { return {kind_, name(), openOver_, true}; }
    Symbol withoutLogarithm() const { return {kind_, name(), openOver_, false}; }
    // without the variable and the loop, which mean nothing outside the analysis of one source file
    Symbol anonymous() const {
        Symbol result = parse(text_);
        result.place_ = place_;
        return result;
    }
    Symbol withoutPlace() const {
        Symbol result = *this;
        result.place_ = std::nullopt;
        return result;
    }

    auto identity() const {
        return std::tie(kind_, isLog_, openOver_, variable_, begin_, length_, place_, isReach_, isTimed_);
    }
    // by the printed text first, which is the order in which results are printed
    friend std::strong_ordering operator<=>(Symbol const &a, Symbol const &b) {
        if (auto order = a.text_ <=> b.text_; order != 0)
            return order;
        return a.identity() <=> b.identity();
    }
    friend bool operator==(Symbol const &a, Symbol const &b) { return (a <=> b) == 0; }

  private:
    SizeKind kind_;
    bool isLog_;
    std::optional<LoopId> openOver_;
    std::string text_;
    std::optional<VariableId> variable_;
    std::size_t begin_; // of the variable, in the name
    std::size_t length_;
    std::optional<PlaceId> place_;
    bool isReach_;
    bool isTimed_;

    static std::string prefix(SizeKind kind, bool isLog) {
        std::string log = isLog ? "log(" : "";
        switch (kind) {
        case SizeKind::plain:
            return log;
        case SizeKind::count:
            return log + "count(";
        case SizeKind::part:
        case SizeKind::total:
            return log + "total(";
        case SizeKind::max:
            return log + "max(";
        case SizeKind::depth:
            return log + "depth(";
        case SizeKind::iterations:
            return log + "iter@";
        case SizeKind::unknown:
            return log + "unknown(";
        }
        std::unreachable();
    }
    std::size_t suffixLength() const {
        return (isLog_ ? 1 : 0) + (kind_ == SizeKind::plain || kind_ == SizeKind::iterations ? 0 : 1);
    }
};

// Coefficients and exponents stop at the largest number. If they wrapped, a term could vanish, and the cost would be
// too low without a sign. The standard library has this from C++26 on.
template <std::signed_integral T> T saturatingAdd(T a, T b) {
    T result{};
    if (!__builtin_add_overflow(a, b, &result))
        return result;
    return a < 0 ? std::numeric_limits<T>::min() : std::numeric_limits<T>::max();
}
template <std::signed_integral T> T saturatingMultiply(T a, T b) {
    T result{};
    if (!__builtin_mul_overflow(a, b, &result))
        return result;
    return (a < 0) != (b < 0) ? std::numeric_limits<T>::min() : std::numeric_limits<T>::max();
}

export using Monomial = std::map<Symbol, int>; // symbol -> exponent

export struct Poly {
    std::map<Monomial, long> terms;

    static Poly constant(long c) {
        Poly p;
        if (c != 0)
            p.terms[{}] = c;
        return p;
    }
    static Poly symbol(Symbol s) {
        Poly p;
        p.terms[{{std::move(s), 1}}] = 1;
        return p;
    }
    // the symbol that is printed as `text`
    static Poly symbol(std::string_view text) { return symbol(Symbol::parse(text)); }

    // What is still worth writing out
    static constexpr std::size_t mostTerms = 256;
    static constexpr int highestDegree = 32;

    int degree() const {
        int highest = 0;
        for (auto const &[monomial, c] : terms) {
            int total = 0;
            for (auto const &[symbol, exponent] : monomial)
                total = saturatingAdd(total, exponent);
            highest = std::max(highest, total);
        }
        return highest;
    }

    // Whether a product of `factors` factors like this one stays small enough to be worth writing out. If not, it is
    // better to give it a name.
    bool isSmall(int factors = 1) const {
        double coefficient = 0;
        for (auto const &[monomial, c] : terms)
            coefficient += static_cast<double>(c);
        return std::pow(static_cast<double>(terms.size()), factors) <= mostTerms &&
               std::pow(coefficient, factors) <= 1e15 && static_cast<double>(degree()) * factors <= highestDegree;
    }

    bool dependsOn(SizeKind kind) const {
        return std::ranges::any_of(terms, [&](auto const &term) {
            return std::ranges::any_of(term.first, [&](auto const &factor) { return factor.first.kind() == kind; });
        });
    }
    // without the constant term
    Poly withoutConstant() const {
        Poly result = *this;
        result.terms.erase(Monomial{});
        return result;
    }

    Poly &operator+=(Poly const &o) {
        for (auto const &[m, c] : o.terms)
            terms[m] = saturatingAdd(terms[m], c);
        return *this;
    }
    friend Poly operator+(Poly a, Poly const &b) { return a += b; }
    // Replace symbols by polynomials (simultaneously). `replacement` maps a symbol to an optional polynomial; symbols
    // without a replacement are kept.
    template <class Replacement> Poly substitute(Replacement const &replacement) const {
        std::map<Symbol, std::optional<Poly>> replacements; // most symbols occur in many terms
        Poly result;
        for (auto const &[m, c] : terms) {
            Poly term;
            Monomial kept;
            Poly factors = constant(1);
            for (auto const &[sym, e] : m) {
                auto it = replacements.find(sym);
                if (it == replacements.end())
                    it = replacements.emplace(sym, replacement(sym)).first;
                if (!it->second)
                    kept[sym] = e;
                else
                    factors = factors * it->second->power(e);
            }
            term.terms[std::move(kept)] = c;
            result += term * factors;
        }
        return result;
    }
    // without the identities of variables and loops: symbols are equal if they are printed the same, and have one place
    Poly anonymous() const {
        return substitute([](Symbol const &s) -> std::optional<Poly> { return symbol(s.anonymous()); });
    }
    // as it is printed: two loops on lines with the same number are the same symbol
    Poly withoutPlaces() const {
        return substitute([](Symbol const &s) -> std::optional<Poly> { return symbol(s.withoutPlace()); });
    }
    // Replace the product `pattern` by `replacement` wherever it divides a term, as often as it divides it
    // (`(a*b)^2*c` with `a*b -> x` becomes `x^2*c`). A pattern of one symbol is plain substitution of that symbol.
    // The user writes the pattern as it is printed, so it stands for symbols at any place.
    Poly rewrite(Monomial const &pattern, Poly const &replacement) const {
        if (pattern.empty())
            return *this;
        Poly result;
        for (auto const &[m, c] : terms) {
            int times = -1;
            for (auto const &[sym, e] : pattern) {
                int found = 0;
                for (auto const &[other, exponent] : m)
                    if (other.withoutPlace() == sym)
                        found = saturatingAdd(found, exponent);
                times = times < 0 ? found / e : std::min(times, found / e);
            }
            Monomial rest = m;
            for (auto const &[sym, e] : pattern) {
                int left = times * e;
                for (auto &[other, exponent] : rest)
                    if (other.withoutPlace() == sym) {
                        int const taken = std::min(left, exponent);
                        exponent -= taken;
                        left -= taken;
                    }
            }
            std::erase_if(rest, [](auto const &factor) { return factor.second == 0; });
            Poly term;
            term.terms[rest] = c;
            result += term * replacement.power(times);
        }
        return result;
    }
    friend Poly operator*(Poly const &a, Poly const &b) {
        Poly r;
        for (auto const &[ma, ca] : a.terms)
            for (auto const &[mb, cb] : b.terms) {
                Monomial m = ma;
                for (auto const &[s, e] : mb)
                    m[s] = saturatingAdd(m[s], e);
                r.terms[m] = saturatingAdd(r.terms[m], saturatingMultiply(ca, cb));
            }
        return r;
    }
    Poly power(int exponent) const {
        Poly result = constant(1);
        if (terms.size() > 1) { // squaring is slower for a sum: it multiplies long results with each other
            for (int k = 0; k < exponent; ++k)
                result = result * *this;
            return result;
        }
        // an exponent can be as large as an `int`
        Poly square = *this;
        while (exponent > 0) {
            if (exponent % 2 == 1)
                result = result * square;
            exponent /= 2;
            if (exponent > 0)
                square = square * square;
        }
        return result;
    }
};

// An upper bound (up to a constant factor) for the logarithm of a size: the logarithm of a product is the sum of the
// logarithms, and so is that of a sum, at most.
export Poly logarithm(Poly const &size) {
    Poly result;
    for (auto const &[m, c] : size.terms)
        for (auto const &[sym, e] : m)
            result.terms[{{sym.logarithm(), 1}}] = 1;
    return result.terms.empty() ? Poly::constant(1) : result;
}

// The cost of all iterations of a loop, given the cost of one.
//
// A term with a part or total that is open over this loop is summed over the iterations: the parts P1, P2, ... of X
// add up to total(X), and P^2 to at most max(X)*total(X). Any other term is multiplied by `iterations`, also if it has
// totals: those were summed over another loop, and this one repeats all of it.
//
// If the loop itself walks one part per iteration of the loop `partitionOf`, the sums only cover that part, and stay
// open over that other loop.
export Poly repeat(Poly const &iterations, LoopId loop, std::optional<LoopId> partitionOf, Poly const &body) {
    Poly multiplied;
    Poly summed;
    for (auto const &[m, c] : body.terms) {
        auto isOpen = [&](Symbol const &s, SizeKind kind) { return s.openOver() == loop && s.kind() == kind; };
        bool covered =
            std::ranges::any_of(m, [&](auto const &f) { return !f.first.isLog() && isOpen(f.first, SizeKind::total); });
        bool absorbed = covered;
        Monomial closed;
        auto const multiplyBy = [&](Symbol const &s, int exponent) { closed[s] = saturatingAdd(closed[s], exponent); };
        for (auto const &[sym, e] : m) {
            if (isOpen(sym, SizeKind::total)) {
                multiplyBy(sym.as(SizeKind::total, sym.isLog() ? std::nullopt : partitionOf), e);
            } else if (isOpen(sym, SizeKind::part)) {
                int longest = e;
                if (!sym.isLog() && !covered) { // one factor is summed; the others are at most the largest part
                    multiplyBy(sym.as(SizeKind::total, partitionOf), 1);
                    --longest;
                    covered = absorbed = true;
                }
                if (longest > 0)
                    multiplyBy(sym.as(SizeKind::max, std::nullopt), longest);
            } else {
                multiplyBy(sym, e);
            }
        }
        long &coefficient = (absorbed ? summed : multiplied).terms[closed];
        coefficient = saturatingAdd(coefficient, c);
    }
    return iterations * multiplied + summed;
}

// Parse a polynomial written as the results print it: sums of products of symbols and integers, with `^` powers and
// grouping parentheses, e.g. `n_tree + n_cycle^2` or `2*(a + b)*total(row_indptr_[...])`. A symbol is any text up
// to the next top-level ` `, `+`, `*` or `^`; brackets inside it are kept, so `count(x)` and `indptr[...]` are
// symbols. A polynomial that is not worth writing out is an error: it could take forever, or reach the largest
// exponent, where different powers look equal.
// Known gap: both can still happen after parsing, if several bounds are applied, or the analyzed code raises a bound to
// a power.
export std::expected<Poly, std::string> parsePoly(std::string_view text) {
    std::size_t pos = 0;
    auto skip = [&] {
        while (pos < text.size() && text[pos] == ' ')
            ++pos;
    };
    auto fail = [&](std::string const &what) {
        return std::unexpected(what + " at position " + std::to_string(pos) + " in '" + std::string(text) + "'");
    };
    // `result`, unless it is too large: what made it so is written at `start`
    auto limited = [&](Poly result, std::size_t start) -> std::expected<Poly, std::string> {
        if (result.terms.size() <= Poly::mostTerms && result.degree() <= Poly::highestDegree)
            return result;
        pos = start;
        return fail(std::format("a degree above {} or more than {} terms", Poly::highestDegree, Poly::mostTerms));
    };
    // the digits at `pos`
    auto parseNumber = [&]<std::signed_integral T>(T &value) {
        auto const [end, error] = std::from_chars(text.data() + pos, text.data() + text.size(), value);
        if (error == std::errc::result_out_of_range)
            value = std::numeric_limits<T>::max();
        pos = static_cast<std::size_t>(end - text.data());
    };
    auto parseSum = [&](this auto &&self) -> std::expected<Poly, std::string> {
        auto parseFactor = [&] -> std::expected<Poly, std::string> {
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
                parseNumber(v);
                base = Poly::constant(v);
            } else {
                std::size_t const start = pos;
                int depth = 0;
                for (; pos < text.size(); ++pos) {
                    char const c = text[pos];
                    if (c == '(' || c == '[' || c == '{') {
                        ++depth;
                    } else if (c == ')' || c == ']' || c == '}') {
                        if (depth == 0)
                            break;
                        --depth;
                    } else if (depth == 0 && (c == ' ' || c == '+' || c == '*' || c == '^')) {
                        break;
                    }
                }
                if (depth != 0)
                    return fail("unbalanced brackets");
                if (pos == start)
                    return fail("expected a symbol, number or '('");
                base = Poly::symbol(text.substr(start, pos - start));
            }
            skip();
            if (pos < text.size() && text[pos] == '^') {
                ++pos;
                skip();
                int e = 0;
                if (pos >= text.size() || !std::isdigit(static_cast<unsigned char>(text[pos])))
                    return fail("expected an exponent");
                std::size_t const start = pos;
                parseNumber(e);
                if (base.degree() == 0) // a number
                    return base.power(e);
                std::expected<Poly, std::string> power = Poly::constant(1);
                for (int k = 0; power && k < e; ++k) // the degree grows, so this ends soon
                    power = limited(*power * base, start);
                return power;
            }
            return base;
        };
        auto const parseProduct = [&] -> std::expected<Poly, std::string> {
            auto product = parseFactor();
            while (product) {
                skip();
                if (pos >= text.size() || text[pos] != '*')
                    break;
                ++pos;
                skip();
                std::size_t const start = pos;
                auto factor = parseFactor();
                if (!factor)
                    return factor;
                product = limited(*product * *factor, start);
            }
            return product;
        };
        auto sum = parseProduct();
        while (sum) {
            skip();
            if (pos >= text.size() || text[pos] != '+')
                break;
            ++pos;
            skip();
            std::size_t const start = pos;
            auto term = parseProduct();
            if (!term)
                return term;
            sum = limited(*sum + *term, start);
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

// (polynomial degree, log degree)
std::pair<int, int> degrees(Monomial const &m, bool withPlaceholders = true) {
    int d = 0;
    int l = 0;
    for (auto const &[s, e] : m)
        if (withPlaceholders || !isPlaceholder(s.kind()))
            (s.isLog() ? l : d) = saturatingAdd(s.isLog() ? l : d, e);
    return {d, l};
}

std::string toString(Monomial const &m) {
    std::string s;
    for (auto const &[sym, e] : m) {
        if (!s.empty())
            s += '*';
        s += sym.text();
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
    auto const v = sortedTerms(p);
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
        auto const it = b.find(sym.first);
        return it != b.end() && it->second >= sym.second;
    });
}

// The terms that matter for large sizes, those of the highest degree first; an empty one for a constant. That is every
// term that no other term dominates: without knowing how the sizes relate, `n_tree + n_cycle^2` cannot be reduced
// further, while `n^2 + n*m` can drop nothing and `n^2 + n` drops `n`.
export std::vector<Monomial> leadingTerms(Poly const &p) {
    auto const v = sortedTerms(p);
    if (v.empty() || v.front().first.empty())
        return {Monomial{}};
    std::vector<Monomial> leading;
    for (auto const &[m, c] : v)
        if (!m.empty() &&
            std::ranges::none_of(v, [&](auto const &o) { return o.first != m && dominatedBy(m, o.first); }))
            leading.push_back(m);
    return leading;
}

export std::string bigO(Poly const &p) {
    std::string s;
    for (auto const &m : leadingTerms(p))
        s += (s.empty() ? "" : " + ") + (m.empty() ? "1" : toString(m));
    return "O(" + s + ")";
}

// The class of the known part: what the class would be if everything that could not be derived were constant.
export std::string_view complexityClass(Poly const &p) {
    std::pair<int, int> highest{0, 0};
    for (auto const &[m, c] : p.terms)
        if (c != 0)
            highest = std::max(highest, degrees(m, false));
    auto const [d, l] = highest;
    if (d == 0)
        return l == 0 ? "constant" : "logarithmic";
    if (l > 0)
        return d == 1 ? "linearithmic" : "polynomial*log";
    return d == 1 ? "linear" : d == 2 ? "quadratic" : d == 3 ? "cubic" : "polynomial";
}

// the symbols in `p` that stand for something that could not be derived, as printed
export std::vector<std::string> placeholders(Poly const &p) {
    std::set<std::string> found;
    for (auto const &[m, c] : p.terms)
        for (auto const &[s, e] : m)
            if (c != 0 && isPlaceholder(s.kind()))
                found.insert(s.withoutLogarithm().text());
    return {found.begin(), found.end()};
}
} // namespace csa
