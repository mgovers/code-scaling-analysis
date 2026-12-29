// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Rows that are given by a range class of the analyzed code, made from `ptr[i]` and `ptr[i + 1]`. They add up to the
// total if the constructor and the iterators of the class are seen to go from the one to the other.
//
// CHECK: ex::derived O(count(Numbers{...}) + total(Numbers{...})) complete
// CHECK: ex::counted O(count(Counted{...}) + total(Counted{...}) + total(inner[...])) complete
// CHECK: ex::pointers O(n + total(Pointers{...})) complete
// CHECK: ex::backwards O(n + total(Numbers{...} | views::reverse)) complete
// CHECK: ex::without_first O(n + total(Numbers{...} | views::drop(...))) complete
// CHECK: ex::only_first O(n + total(Numbers{...} | views::take(...))) complete
// CHECK: ex::with_negation O(n + total(Negating{...})) complete
//
// Classes that take the same arguments, but start at 0 for every row, end somewhere else, change the end afterwards, or
// have an iterator that can step over the end
//
// CHECK: ex::from_zero O(count(FromZero{...})*n) complete
// CHECK: ex::squared O(count(Squared{...})*n) complete
// CHECK: ex::extended O(count(Extended{...})*n) complete
// CHECK: ex::by_two O(count(ByTwo{...})*n) complete
//
// Only the base class is returned, which starts at 0. A bit-field gives the same numbers again for larger ones. The
// `size()` of a class can be more than what is between its ends.
//
// CHECK: ex::sliced O(count(cut(...))*n) complete
// CHECK: ex::shortened O(count(Short{...})*n + n*total(inner[...])) complete
// CHECK: ex::by_own_size O(count(SquareSize{...})*n) complete
//
// A class that is its own iterator, with several overloads
//
// CHECK: ex::own_iterator O(count(range)*ptr[...]) complete
//
// The loop can set the number back through a reference, and so walk a row again
//
// CHECK: ex::set_back O(count(Changeable{...})*ptr[...]) complete
//
// Rows that are each walked once, which is not seen: the iterator computes each of them
//
// XFAIL: ex::grouped O(count(groups) + total(groups))
// CHECK: ex::grouped O(count(group)*count(groups)) complete

#include <ranges>
#include <vector>

namespace ex {
struct Numbers : std::ranges::iota_view<long, long> {
    using std::ranges::iota_view<long, long>::iota_view;
    explicit Numbers(long stop) : std::ranges::iota_view<long, long>{0L, stop} {}
};
void derived(std::vector<long> const &ptr, long n) {
    for (long const i : Numbers{n}) {
        for ([[maybe_unused]] long const k : Numbers{ptr[i], ptr[i + 1]}) {
        }
    }
}

struct Counter {
    long value;
    long operator*() const { return value; }
    Counter &operator++() {
        ++value;
        return *this;
    }
    bool operator!=(Counter const &other) const { return value != other.value; }
};
class Counted {
  public:
    Counted(long first, long last) : first_{first}, last_{last} {}
    Counter begin() const { return {first_}; }
    Counter end() const { return {last_}; }

  private:
    long first_;
    long last_;
};
void counted(std::vector<long> const &ptr, long const *inner, long n) {
    for (long const i : Counted{0, n}) {
        for (long const j : Counted{ptr[i], ptr[i + 1]}) {
            for (long k = inner[j]; k < inner[j + 1]; ++k) {
            }
        }
    }
}

struct Pointers {
    int const *first;
    int const *last;
    int const *begin() const { return first; }
    int const *end() const { return last; }
};
int pointers(int const *data, std::vector<long> const &ptr, long n) {
    int sum = 0;
    for (long i = 0; i < n; ++i) {
        for (int const x : Pointers{data + ptr[i], data + ptr[i + 1]}) {
            sum += x;
        }
    }
    return sum;
}

struct FromZero {
    long first;
    long last;
    Counter begin() const { return {0}; }
    Counter end() const { return {last}; }
};
void from_zero(std::vector<long> const &ptr, long n) {
    for (long i = 0; i < n; ++i) {
        for ([[maybe_unused]] long const k : FromZero{ptr[i], ptr[i + 1]}) {
        }
    }
}
struct Squared : std::ranges::iota_view<long, long> {
    Squared(long first, long last) : std::ranges::iota_view<long, long>{first, last * last} {}
};
void squared(std::vector<long> const &ptr, long n) {
    for (long i = 0; i < n; ++i) {
        for ([[maybe_unused]] long const k : Squared{ptr[i], ptr[i + 1]}) {
        }
    }
}
class Extended {
  public:
    Extended(long first, long last) : first_{first}, last_{last} { last_ += 1000 * last; }
    Counter begin() const { return {first_}; }
    Counter end() const { return {last_}; }

  private:
    long first_;
    long last_;
};
void extended(std::vector<long> const &ptr, long n) {
    for (long i = 0; i < n; ++i) {
        for ([[maybe_unused]] long const k : Extended{ptr[i], ptr[i + 1]}) {
        }
    }
}
struct TwoStep {
    unsigned value;
    unsigned operator*() const { return value; }
    TwoStep &operator++() {
        value += 2;
        return *this;
    }
    bool operator!=(TwoStep const &other) const { return value != other.value; }
};
struct ByTwo {
    unsigned first;
    unsigned last;
    TwoStep begin() const { return {first}; }
    TwoStep end() const { return {last}; }
};
void by_two(std::vector<unsigned> const &ptr, long n) {
    for (long i = 0; i < n; ++i) {
        for ([[maybe_unused]] unsigned const k : ByTwo{ptr[i], ptr[i + 1]}) {
        }
    }
}

struct Slice : FromZero {
    long from;
    long to;
    Slice(long first, long last) : FromZero{0, last}, from{first}, to{last} {}
    Counter begin() const { return {from}; }
    Counter end() const { return {to}; }
};
FromZero cut(std::vector<long> const &ptr, long i) { return Slice{ptr[i], ptr[i + 1]}; }
void sliced(std::vector<long> const &ptr, long n) {
    for (long i = 0; i < n; ++i) {
        for ([[maybe_unused]] long const k : cut(ptr, i)) {
        }
    }
}
struct Short {
    unsigned first : 4;
    unsigned last : 4;
    Short(unsigned from, unsigned to) : first(from), last(to) {}
    Counter begin() const { return {first}; }
    Counter end() const { return {last}; }
};
void shortened(std::vector<unsigned> const &ptr, long const *inner, long n) {
    for (long i = 0; i < n; ++i) {
        for (long const j : Short{ptr[i], ptr[i + 1]}) {
            for (long k = inner[j]; k < inner[j + 1]; ++k) {
            }
        }
    }
}
struct SquareSize {
    long first;
    long last;
    Counter begin() const { return {first}; }
    Counter end() const { return {last}; }
    long size() const { return last * last; }
};
void by_own_size(std::vector<long> const &ptr, long n) {
    for (long i = 0; i < n; ++i) {
        for (long k = 0; k < SquareSize{ptr[i], ptr[i + 1]}.size(); ++k) {
        }
    }
}
struct Itself {
    long value;
    long last;
    long operator*() const { return value; }
    Itself &operator++() {
        ++value;
        return *this;
    }
    bool operator!=(Itself const &other) const { return value != other.value; }
    Itself begin() & { return *this; }
    Itself begin() const & { return *this; }
    Itself begin() && { return *this; }
    Itself begin() const && { return *this; }
    Itself end() const { return {last, last}; }
};
void own_iterator(Itself range, long const *ptr) {
    for (long const i : range) {
        for (long k = ptr[i]; k < ptr[i + 1]; ++k) {
        }
    }
}

struct NegatingCounter {
    long value;
    long operator*() const { return value; }
    NegatingCounter &operator++() {
        value += 1;
        return *this;
    }
    bool operator==(NegatingCounter const &other) const { return value == other.value; }
    bool operator!=(NegatingCounter const &other) const { return !(*this == other); }
};
struct Negating {
    long first;
    long last;
    NegatingCounter begin() const { return {first}; }
    NegatingCounter end() const { return {last}; }
};
void with_negation(std::vector<long> const &ptr, long n) {
    for (long i = 0; i < n; ++i) {
        for ([[maybe_unused]] long const k : Negating{ptr[i], ptr[i + 1]}) {
        }
    }
}

void backwards(std::vector<long> const &ptr, long n) {
    for (long i = 0; i < n; ++i) {
        for ([[maybe_unused]] long const k : Numbers{ptr[i], ptr[i + 1]} | std::views::reverse) {
        }
    }
}
void without_first(std::vector<long> const &ptr, long n) {
    for (long i = 0; i < n; ++i) {
        for ([[maybe_unused]] long const k : Numbers{ptr[i], ptr[i + 1]} | std::views::drop(1)) {
        }
    }
}
void only_first(std::vector<long> const &ptr, long n, long most) {
    for (long i = 0; i < n; ++i) {
        for ([[maybe_unused]] long const k : Numbers{ptr[i], ptr[i + 1]} | std::views::take(most)) {
        }
    }
}

struct Reference {
    long &value;
    long &operator*() const { return value; }
    Reference &operator++() {
        ++value;
        return *this;
    }
    bool operator!=(Reference const &other) const { return value != other.value; }
};
struct Changeable {
    long first;
    long last;
    Reference begin() { return {first}; }
    Reference end() { return {last}; }
};
void set_back(std::vector<long> const &ptr, bool *again, long n) {
    for (long &i : Changeable{0, n}) {
        for (long k = ptr[i]; k < ptr[i + 1]; ++k) {
        }
        if (again[i]) {
            again[i] = false;
            --i;
        }
    }
}

class Groups {
  public:
    struct Iterator {
        std::vector<long> const *ptr;
        long group;
        Numbers operator*() const { return Numbers{(*ptr)[group], (*ptr)[group + 1]}; }
        Iterator &operator++() {
            ++group;
            return *this;
        }
        bool operator!=(Iterator const &other) const { return group != other.group; }
    };
    Iterator begin() const { return {&ptr_, 0}; }
    Iterator end() const { return {&ptr_, static_cast<long>(ptr_.size()) - 1}; }

  private:
    std::vector<long> ptr_;
};
void grouped(Groups const &groups) {
    for (auto const group : groups) {
        for ([[maybe_unused]] long const k : group) {
        }
    }
}
} // namespace ex
