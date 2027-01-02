// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Enums with operators of the user, in calls of the standard library. What such a call costs is how often the library
// applies an operator, times what that operator costs. For two enums that is the built-in one, which is constant,
// unless the user wrote one that fits: that one then runs instead. The analysis finds those in the code of the library.
// It does not know how often that runs them, so it marks the call as incomplete if one of them is not known to be
// constant.
//
// `slow` goes through a global table. The right answers for what it marks are the ones with `count(table)`; those
// without are what it gives, and only right together with the mark.
//
// XFAIL: ex::equals O(count(a)*count(table))
// XFAIL: ex::uniques O(count(table)*count(v))
// XFAIL: ex::equal_object O(count(table))
// XFAIL: ex::plus_object O(count(table))
// CHECK: ex::equals O(count(a)) incomplete
// CHECK: ex::uniques O(count(v)) incomplete
// CHECK: ex::equal_object O(1) incomplete
// CHECK: ex::plus_object O(1) incomplete
//
// Where the operator is: a friend that only the types of the arguments can find; in another namespace, which the
// library does not find, so that the built-in one runs; and a global one that is declared before the library is
// included, which is found because namespace std has no `%`.
//
// CHECK: ex::finds_friend O(count(v)) incomplete
// CHECK: ex::finds_elsewhere O(count(v)) complete
// CHECK: ex::early_modulus O(1) incomplete
//
// Which operator it is: a template, where nothing is built in (but between a template and what is built in, the latter
// is chosen); `<=>` instead of `<`; `==` instead of `!=`; one for an enum and a number; one for an enum and a class
// that the number or pointer is converted to; one for an enum and a class of the library; one that is only declared
// here; and a template of which the instance is in another file.
//
// CHECK: ex::plus_template O(1) incomplete
// CHECK: ex::larger_template O(1) complete
// CHECK: ex::larger_three_way O(1) incomplete
// CHECK: ex::not_equal_object O(1) incomplete
// CHECK: ex::finds_in_numbers O(count(v)) incomplete
// CHECK: ex::plus_converted O(1) incomplete
// CHECK: ex::minus_converted_pointer O(1) incomplete
// CHECK: ex::finds_ordering O(count(v)) incomplete
// CHECK: ex::finds_declared O(count(v)) incomplete
// CHECK: ex::plus_extern O(1) incomplete
//
// inside another value, and an enum without a scope
//
// CHECK: ex::equal_pairs O(1) incomplete
// CHECK: ex::equal_optionals_of_pairs O(1) incomplete
// CHECK: ex::finds_pair O(count(v)) incomplete
// CHECK: ex::equal_vectors O(1) incomplete
// CHECK: ex::finds_unscoped O(count(v)) incomplete
// CHECK: ex::sums_unscoped O(count(v)) incomplete
//
// The library compares pairs with `<=>`, which is built in for this enum. But that needs all other comparisons too: if
// one is deleted, it uses `<` instead, which is slow. So it does if `>` takes references, because then the built-in one
// fits as well and neither is chosen, and if the `<=>` of the user does not return an ordering.
//
// CHECK: ex::less_pairs_without_greater O(1) incomplete
// CHECK: ex::less_pairs_by_reference O(1) incomplete
// CHECK: ex::less_pairs_by_number O(1) incomplete
//
// The `==` of this enum is constant, but the library applies `&&` to what it returns, which is slow.
//
// CHECK: ex::equal_pairs_of_three O(1) incomplete
//
// What one operator returns is the operand of the next: the `*` of the enum is constant and gives a number or a class,
// but the `+` for that is slow. And `==` is the built-in one, but there is a slow `+` for what that gives.
//
// CHECK: ex::sums_numbers O(count(a)) incomplete
// CHECK: ex::sums_products O(count(a)) incomplete
// CHECK: ex::sums_conditions O(count(a)) incomplete
//
// A class that is made from anything.
//
// CHECK: ex::finds_anything O(count(v)) incomplete
//
// The algorithm gets a function, but also applies `+` to what that returns. And a string compares its characters.
//
// CHECK: ex::sums_results O(count(v)) incomplete
// CHECK: ex::finds_character O(count(s)) incomplete
//
// Counting up with the `++` of the enum: in the iterator of a view, and in an algorithm.
//
// CHECK: ex::steps O(1) incomplete
// CHECK: ex::steps_by_two O(1) incomplete
// CHECK: ex::second_of_view O(1) incomplete
// CHECK: ex::numbers O(count(v)) incomplete
//
// Copying a tree does not compare the elements in libstdc++. Some other libraries do.
//
// CHECK: ex::copies_set O(count(s)) complete
//
// A predicate returns an enum with a slow `!`. Some libraries apply that in this algorithm, but libstdc++ does not.
//
// CHECK: ex::finds_answer O(count(v)) complete
//
// Here `|` uses `std::max`, which does not use `|`. So nothing calls itself, also if there is a function in between.
//
// CHECK: ex::larger_level O(1) complete
// CHECK: ex::worst O(1) complete
// CHECK: ex::worst_of O(count(v)) complete
//
// Only pointers to the enum are compared, and sorting does not apply the slow `+`, although it fits.
//
// CHECK: ex::finds_pointer O(count(v)) complete
// CHECK: ex::sorts_turned_pairs O(count(v)*log(count(v))) complete
// CHECK: ex::sorts_turned O(count(v)*log(count(v))) complete
//
// An operator of the user for a pair that the enum is in.
//
// XFAIL: ex::sorts_own_pairs O(count(table)*count(v)*log(count(v)))
// CHECK: ex::sorts_own_pairs O(count(v)*log(count(v))) incomplete
//
// The code that the library has for this enum is in another file, so what it runs is not known.
//
// But it cannot be an operator of the user for an enum of the library.
//
// CHECK: ex::sorts_extern O(count(v)*log(count(v))) incomplete
// CHECK: ex::removes_extern O(count(v)) incomplete
// CHECK: ex::sorts_extern_bytes O(count(v)*log(count(v))) complete
//
// Code that is left out when compiling does not run, so there is no code of the library for it either.
//
// CHECK: ex::traces O(1) complete
//
// Going through a view of such an enum applies none of its operators.
//
// CHECK: ex::counts_reversed O(count(v | views::reverse)) complete
// CHECK: ex::counts_values O(count(m | views::values)) complete
// CHECK: ex::counts_first O(count(views::drop(...))) complete
// CHECK: ex::counts_transformed O(count(v | views::transform(...))) complete
//
// Controls: an enum without operators, one with constant ones (also if that returns another enum), and one that is
// converted to a class with a slow `==`: without an operand of a class, only operators that name the enum itself fit.
//
// CHECK: ex::equals_plain O(count(a)) complete
// CHECK: ex::uniques_plain O(count(v)) complete
// CHECK: ex::equals_fast O(count(a)) complete
// CHECK: ex::uniques_fast O(count(v)) complete
// CHECK: ex::equal_pairs_fast O(1) complete
// CHECK: ex::plus_fast O(1) complete
// CHECK: ex::larger_bit O(1) complete
// CHECK: ex::finds_neighbour O(count(v)) complete
// CHECK: ex::larger_byte O(1) complete
//
// Controls: a constant operator that returns a class, a slow one that is never used, and slow ones that do not fit: an
// enum with a scope is not converted to a number or a string.
//
// CHECK: ex::finds_flag O(count(v)) complete
// CHECK: ex::finds_unused O(count(v)) complete
// CHECK: ex::finds_scaled O(count(v)) complete
// CHECK: ex::finds_scaled_in_array O(1) complete
// CHECK: ex::larger_unscoped O(1) complete
// CHECK: ex::sorts_unscoped O(count(v)*log(count(v))) complete
// CHECK: ex::finds_combined O(count(v)) complete
//
// Not repaired: a `swap` of the user for an enum.
//
// XFAIL: ex::reverses_swapped O(count(table)*count(v))
//
// Controls: the slow enum where no operator runs on it, because it is only copied, the function that is given does all,
// or there is nothing to compare with.
//
// CHECK: ex::copies O(count(v)) complete
// CHECK: ex::copies_pairs O(count(v)) complete
// CHECK: ex::adds O(1) complete
// CHECK: ex::exchanges O(1) complete
// CHECK: ex::makes_pair O(1) complete
// CHECK: ex::reads_optional O(1) complete
// CHECK: ex::sorts_by_number O(count(v)*log(count(v))) complete
// CHECK: ex::counts O(count(v)) complete
// CHECK: ex::transforms O(count(v)) complete
// CHECK: ex::is_empty O(1) complete
//
// Two optionals are compared with `<=>` like two pairs, which is built in for the slow enum.
//
// CHECK: ex::less_optionals O(1) complete
//
// the same enum with only a slow `<`: `==` is still the built-in one
//
// CHECK: ex::equal_ordered_pairs O(1) complete

namespace early {
enum class Early { a, b };
int limit;
} // namespace early
early::Early operator%(early::Early a, early::Early) {
    int sum = 0;
    for (int i = 0; i < early::limit; ++i) {
        sum += i;
    }
    return sum == 0 ? early::Early::b : a;
}

#include <algorithm>
#include <array>
#include <compare>
#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <numeric>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace ex {
std::vector<int> table;
int slow() {
    int sum = 0;
    for (int const x : table) {
        sum += x;
    }
    return sum;
}

enum class E { a, b };
bool operator<(E a, E b) { return static_cast<int>(a) + slow() < static_cast<int>(b); }
bool operator==(E a, E b) { return static_cast<int>(a) + slow() == static_cast<int>(b); }
E operator+(E a, E b) { return slow() == 0 ? a : b; }

struct Holder {
    enum class Kind { a, b };
    friend bool operator==(Kind a, Kind b) { return static_cast<int>(a) + slow() == static_cast<int>(b); }
};
enum class Apart { a, b };
enum class ThreeWay { a, b };
auto operator<=>(ThreeWay a, ThreeWay b) { return static_cast<int>(a) + slow() <=> static_cast<int>(b); }
enum class Mixed { a, b };
bool operator==(int a, Mixed b) { return a + slow() == static_cast<int>(b); }
enum class Declared { a, b };
bool operator==(Declared a, Declared b);
enum Unscoped { first, second };
bool operator==(Unscoped a, Unscoped b) { return static_cast<int>(a) + slow() == static_cast<int>(b); }
Unscoped operator+(Unscoped a, Unscoped b) { return slow() == 0 ? a : b; }
Unscoped &operator++(Unscoped &a) { return a = slow() == 0 ? first : second; }
Unscoped operator++(Unscoped &a, int) { return ++a; }
enum class Ordered { a, b };
bool operator<(Ordered a, Ordered b) { return static_cast<int>(a) + slow() < static_cast<int>(b); }
enum class NoGreater { a, b };
bool operator<(NoGreater a, NoGreater b) { return static_cast<int>(a) + slow() < static_cast<int>(b); }
bool operator>(NoGreater a, NoGreater b) = delete;

enum Answer { no, yes };
bool operator!(Answer a) { return slow() + static_cast<int>(a) == 0; }

enum class ByReference { a, b };
bool operator<(ByReference a, ByReference b) { return static_cast<int>(a) + slow() < static_cast<int>(b); }
bool operator>(ByReference const &a, ByReference const &b) { return static_cast<int>(a) > static_cast<int>(b); }
enum class ByNumber { a, b };
bool operator<(ByNumber a, ByNumber b) { return static_cast<int>(a) + slow() < static_cast<int>(b); }
int operator<=>(ByNumber a, ByNumber b) { return static_cast<int>(a) - static_cast<int>(b); }
enum Three { no_one, one, both };
Three operator==(Three a, Three b) { return static_cast<int>(a) == static_cast<int>(b) ? both : no_one; }
Three operator&&(Three a, Three b) { return slow() == 0 ? a : b; }
enum class Ordering { less, other };
bool operator==(std::strong_ordering a, Ordering) { return a < 0 && slow() == 0; }

enum class Level { low, high };
Level operator|(Level a, Level b) { return std::max(a, b); }
struct Flags {
    int bits;
};
enum class Flag { a = 1, b = 2 };
Flags operator|(Flag a, Flag b) { return {static_cast<int>(a) | static_cast<int>(b)}; }
template <class T> struct InTemplate {
    enum class Kind { a, b };
    friend Kind operator|(Kind a, Kind b) { return slow() == 0 ? a : b; }
};
enum class Scaled { a, b };
Scaled operator*(Scaled a, int n) {
    for (int i = 0; i < n; ++i) {
        a = a == Scaled::a ? Scaled::b : Scaled::a;
    }
    return a;
}
std::string operator+(std::string const &text, Scaled) { return text; }
Scaled times(Scaled a) { return a * 3; }
std::string with(std::string const &text) { return text + Scaled::a; }

enum class Factor { a, b };
int operator*(Factor a, Factor b) { return static_cast<int>(a) * static_cast<int>(b); }
Factor operator+(Factor a, int n) { return slow() + n == 0 ? a : Factor::b; }
struct Product {
    int k;
};
enum class Term { a, b };
Product operator*(Term a, Term b) { return {static_cast<int>(a) * static_cast<int>(b)}; }
Term operator+(Term a, Product b) { return slow() + b.k == 0 ? a : Term::b; }
struct Anything {
    Anything(...) {}
};
enum class Unlike { a, b };
bool operator==(Unlike, Anything) { return slow() == 0; }
enum class Step { a, b, c };
Step &operator++(Step &a) { return a = a == Step::a ? Step::b : Step::c; }
Step operator++(Step &a, int) { return std::exchange(a, a == Step::a ? Step::b : Step::c); }
Step &operator--(Step &a) { return a = a == Step::c ? Step::b : Step::a; }
Step operator--(Step &a, int) { return std::exchange(a, a == Step::c ? Step::b : Step::a); }
int operator-(Step a, Step b) { return static_cast<int>(a) - static_cast<int>(b); }
Step &operator+=(Step &a, int n) { return a = slow() == n ? Step::a : Step::c; }
Step &operator-=(Step &a, int n) { return a = slow() == n ? Step::a : Step::c; }
Step operator+(Step a, int n) { return a += n; }
Step operator+(int n, Step a) { return a += n; }
Step operator-(Step a, int n) { return a -= n; }

enum Importance { debug, warning };
std::string operator+(std::string const &text, Importance) { return text; }
std::string logs(std::string const &text) { return text + debug; }
enum class Option { a = 1, b = 2 };
struct Options {
    int bits;
};
Options operator|(Option a, Option b) { return {static_cast<int>(a) | static_cast<int>(b)}; }
Options operator|(Options a, Option b) { return {a.bits | static_cast<int>(b)}; }
Options all_options() { return Option::a | Option::b | Option::a; }

enum class Kept { a, b };
bool operator<(Kept a, Kept b) { return static_cast<int>(a) + slow() < static_cast<int>(b); }
bool operator==(Kept a, Kept b) { return static_cast<int>(a) + slow() == static_cast<int>(b); }
} // namespace ex
extern template class std::list<ex::Kept>;
extern template class std::list<std::tuple<int, ex::Kept>>;
extern template class std::list<std::byte>;
namespace ex {
void sorts_extern(std::list<Kept> &v) { v.sort(); }
void removes_extern(std::list<std::tuple<int, Kept>> &v, std::tuple<int, Kept> const &kept) { v.remove(kept); }
void sorts_extern_bytes(std::list<std::byte> &v) { v.sort(); }

enum class Color { red, green };
constexpr bool is_traced = false;
int traces(std::map<int, Color> const &m, int k) {
    if constexpr (is_traced)
        k += static_cast<int>(m.size());
    return k;
}

enum class Status { ok, warning, error };
Status worst(Status a, Status b) { return std::max(a, b); }
Status operator|(Status a, Status b) { return worst(a, b); }
Status worst_of(std::vector<Status> const &v) {
    Status result = Status::ok;
    for (Status const s : v)
        result = result | s;
    return result;
}
enum class Turned { a, b };
Turned operator+(Turned a, int n) { return slow() + n == 0 ? a : Turned::b; }
Turned turns(Turned a) { return a + 3; }

enum class Inside { a, b };
bool operator<(std::pair<int, Inside> const &a, std::pair<int, Inside> const &b) { return a.first + slow() < b.first; }
enum class Swapped { a, b };
void swap(Swapped &a, Swapped &b) noexcept {
    Swapped const x = slow() == 0 ? a : b;
    a = b;
    b = x;
}

enum class Plain { a, b };
enum class Fast { a, b };
bool operator==(Fast a, Fast b) { return static_cast<int>(a) % 2 == static_cast<int>(b) % 2; }
Fast operator+(Fast a, Fast b) { return a == b ? a : b; }
enum class Mask { none, all };
enum class Bit { a, b };
Mask operator|(Bit a, Bit b) { return a < b ? Mask::none : Mask::all; }
enum class Neighbour { a, b };
struct Number {
    Number(Neighbour) {}
};
bool operator==(Number const &, Number const &) { return slow() == 0; }
} // namespace ex

namespace elsewhere {
bool operator==(ex::Apart a, ex::Apart b) { return static_cast<int>(a) + ex::slow() == static_cast<int>(b); }
} // namespace elsewhere

namespace generic {
enum class Unit { a, b };
template <class T> T operator+(T a, T b) { return ex::slow() == 0 ? a : b; }
enum class Level { a, b };
template <class T> bool operator<(T a, T b) { return static_cast<int>(a) + ex::slow() < static_cast<int>(b); }
} // namespace generic

namespace converted {
enum class Unit { a, b };
struct Any {
    int k;
    Any(int x) : k{x} {}
};
Any operator+(Unit, Any a) {
    a.k += ex::slow();
    return a;
}
struct Condition {
    bool holds;
    Condition(bool x) : holds{x} {}
};
int operator-(Unit, Condition x) { return x.holds ? ex::slow() : 0; }
enum class Outside { a, b };
template <class T> T operator-(T a, T b) { return ex::slow() == 0 ? a : b; }
extern template Outside operator-(Outside, Outside);
} // namespace converted

namespace ex {
bool equals(std::vector<E> const &a, std::vector<E> const &b) { return std::equal(a.begin(), a.end(), b.begin()); }
auto uniques(std::vector<E> &v) { return std::unique(v.begin(), v.end()); }
bool equal_object(E a, E b) { return std::equal_to<>{}(a, b); }
E plus_object(E a, E b) { return std::plus<>{}(a, b); }

auto finds_friend(std::vector<Holder::Kind> const &v) { return std::find(v.begin(), v.end(), Holder::Kind::a); }
auto finds_elsewhere(std::vector<Apart> const &v) { return std::find(v.begin(), v.end(), Apart::a); }
early::Early early_modulus(early::Early a, early::Early b) { return std::modulus<>{}(a, b); }

generic::Unit plus_template(generic::Unit a, generic::Unit b) { return std::plus<>{}(a, b); }
generic::Level larger_template(generic::Level a, generic::Level b) { return std::max(a, b); }
ThreeWay larger_three_way(ThreeWay a, ThreeWay b) { return std::max(a, b); }
bool not_equal_object(E a, E b) { return std::not_equal_to<>{}(a, b); }
auto finds_in_numbers(std::vector<int> const &v) { return std::find(v.begin(), v.end(), Mixed::a); }
int plus_converted(converted::Unit a, int b) { return std::plus<>{}(a, b).k; }
int minus_converted_pointer(converted::Unit a, int *b) { return std::minus<>{}(a, b); }
auto finds_ordering(std::vector<std::strong_ordering> const &v) {
    return std::find(v.begin(), v.end(), Ordering::less);
}
converted::Outside plus_extern(converted::Outside a, converted::Outside b) { return std::minus<>{}(a, b); }
auto finds_declared(std::vector<Declared> const &v) { return std::find(v.begin(), v.end(), Declared::a); }

bool equal_pairs(std::pair<int, E> const &a, std::pair<int, E> const &b) { return a == b; }
using OptionalPair = std::optional<std::pair<E, int>>;
bool equal_optionals_of_pairs(OptionalPair const &a, OptionalPair const &b) { return a == b; }
auto finds_pair(std::vector<std::pair<E, int>> const &v, std::pair<E, int> const &p) {
    return std::find(v.begin(), v.end(), p);
}
bool equal_vectors(std::vector<E> const &a, std::vector<E> const &b) { return a == b; }
auto finds_unscoped(std::vector<Unscoped> const &v) { return std::find(v.begin(), v.end(), first); }
Unscoped sums_unscoped(std::vector<Unscoped> const &v) { return std::accumulate(v.begin(), v.end(), first); }

bool less_pairs_without_greater(std::pair<NoGreater, int> const &a, std::pair<NoGreater, int> const &b) {
    return a < b;
}

bool less_pairs_by_reference(std::pair<ByReference, int> const &a, std::pair<ByReference, int> const &b) {
    return a < b;
}
bool less_pairs_by_number(std::pair<ByNumber, int> const &a, std::pair<ByNumber, int> const &b) { return a < b; }
bool equal_pairs_of_three(std::pair<Three, Three> const &a, std::pair<Three, Three> const &b) { return a == b; }

Factor sums_numbers(std::vector<Factor> const &a, std::vector<Factor> const &b) {
    return std::inner_product(a.begin(), a.end(), b.begin(), Factor::a);
}
Term sums_products(std::vector<Term> const &a, std::vector<Term> const &b) {
    return std::inner_product(a.begin(), a.end(), b.begin(), Term::a);
}
Factor sums_conditions(std::vector<Factor> const &a, std::vector<Factor> const &b) {
    return std::inner_product(a.begin(), a.end(), b.begin(), Factor::a, std::plus<>{}, std::equal_to<>{});
}
auto finds_anything(std::vector<int> const &v) { return std::find(v.begin(), v.end(), Unlike::a); }

E sums_results(std::vector<int> const &v) {
    return std::transform_reduce(v.begin(), v.end(), E::a, std::plus<>{}, [](int x) { return x == 0 ? E::a : E::b; });
}

bool finds_character(std::basic_string<E> const &s) { return s.find(E::a) != std::basic_string<E>::npos; }

std::set<E> copies_set(std::set<E> const &s) { return s; }
auto finds_answer(std::vector<int> const &v) {
    return std::find_if_not(v.begin(), v.end(), [](int x) { return x == 0 ? yes : no; });
}

void steps() {
    auto const all = std::views::iota(first, second);
    auto at = all.begin();
    ++at;
}
Step steps_by_two() {
    auto const all = std::views::iota(Step::a, Step::c);
    auto at = all.begin();
    at += 2;
    return *at;
}
Step second_of_view() {
    auto const all = std::views::iota(Step::a, Step::c);
    return all[1];
}
void numbers(std::vector<int> &v) { std::iota(v.begin(), v.end(), first); }

bool equals_plain(std::vector<Plain> const &a, std::vector<Plain> const &b) {
    return std::equal(a.begin(), a.end(), b.begin());
}
auto uniques_plain(std::vector<Plain> &v) { return std::unique(v.begin(), v.end()); }
bool equals_fast(std::vector<Fast> const &a, std::vector<Fast> const &b) {
    return std::equal(a.begin(), a.end(), b.begin());
}
auto uniques_fast(std::vector<Fast> &v) { return std::unique(v.begin(), v.end()); }
bool equal_pairs_fast(std::pair<int, Fast> const &a, std::pair<int, Fast> const &b) { return a == b; }
Fast plus_fast(Fast a, Fast b) { return std::plus<>{}(a, b); }
Bit larger_bit(Bit a, Bit b) { return std::max(a, b); }
auto finds_neighbour(std::vector<Neighbour> const &v) { return std::find(v.begin(), v.end(), Neighbour::a); }

Level larger_level(Level a, Level b) { return std::max(a | b, b); }
int joins_flags() { return (Flag::a | Flag::b).bits; }
auto finds_flag(std::vector<Flag> const &v) { return std::find(v.begin(), v.end(), Flag::a); }
auto finds_unused(std::vector<InTemplate<int>::Kind> const &v) {
    return std::find(v.begin(), v.end(), InTemplate<int>::Kind::a);
}
auto finds_scaled(std::vector<Scaled> const &v) { return std::find(v.begin(), v.end(), Scaled::a); }

constexpr std::array<Scaled, 2> both_scaled{Scaled::a, Scaled::b};
auto finds_scaled_in_array(Scaled a) { return std::find(both_scaled.begin(), both_scaled.end(), a); }
Importance larger_unscoped(Importance a, Importance b) { return std::max(a, b); }
void sorts_unscoped(std::vector<Importance> &v) { std::sort(v.begin(), v.end()); }
auto finds_combined(std::vector<Option> const &v) { return std::find(v.begin(), v.end(), Option::a); }

void sorts_own_pairs(std::vector<std::pair<int, Inside>> &v) { std::sort(v.begin(), v.end()); }
void reverses_swapped(std::vector<Swapped> &v) { std::reverse(v.begin(), v.end()); }

auto finds_pointer(std::vector<E *> const &v, E *p) { return std::find(v.begin(), v.end(), p); }
void sorts_turned_pairs(std::vector<std::pair<int, Turned>> &v) { std::sort(v.begin(), v.end()); }
void sorts_turned(std::vector<Turned> &v) { std::sort(v.begin(), v.end(), std::greater<>{}); }

int counts_reversed(std::vector<E> const &v) {
    int count = 0;
    for (E const e : v | std::views::reverse)
        count += static_cast<int>(e);
    return count;
}
int counts_values(std::map<int, E> const &m) {
    int count = 0;
    for (E const e : m | std::views::values)
        count += static_cast<int>(e);
    return count;
}
int counts_first(std::vector<E> const &v) {
    int count = 0;
    for (E const e : std::views::drop(v, 1))
        count += static_cast<int>(e);
    return count;
}
int counts_transformed(std::vector<E> const &v) {
    int count = 0;
    for (int const e : v | std::views::transform([](E x) { return static_cast<int>(x); }))
        count += e;
    return count;
}

std::byte larger_byte(std::byte a, std::byte b) { return std::max(a, b); }

void copies(std::vector<E> const &v, std::vector<E> &to) { std::copy(v.begin(), v.end(), to.begin()); }
void copies_pairs(std::vector<std::pair<E, int>> const &v, std::vector<std::pair<E, int>> &to) {
    std::copy(v.begin(), v.end(), to.begin());
}
void adds(std::vector<std::pair<E, int>> &v, std::pair<E, int> const &p) { v.push_back(p); }
E exchanges(E &a, E b) { return std::exchange(a, b); }
auto makes_pair(E a, E b) { return std::make_pair(a, b); }
E reads_optional(std::optional<E> const &a) { return a.value_or(E::b); }
void sorts_by_number(std::vector<E> &v) {
    std::sort(v.begin(), v.end(), [](E a, E b) { return static_cast<int>(a) < static_cast<int>(b); });
}
auto counts(std::vector<E> const &v) {
    return std::count_if(v.begin(), v.end(), [](E x) { return static_cast<int>(x) == 0; });
}
void transforms(std::vector<int> const &v, std::vector<E> &to) {
    std::transform(v.begin(), v.end(), to.begin(), [](int x) { return x == 0 ? E::a : E::b; });
}
bool less_optionals(std::optional<E> const &a, std::optional<E> const &b) { return a < b; }
bool is_empty(std::optional<E> const &a) { return a == std::nullopt; }

bool equal_ordered_pairs(std::pair<Ordered, int> const &a, std::pair<Ordered, int> const &b) { return a == b; }
} // namespace ex
