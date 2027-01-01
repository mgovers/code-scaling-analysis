// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Clang only makes the default argument of an instance of a template if a call leaves it out. Here, `for_each` does
// that in another file, so this one does not show that it runs: the result has to be marked. In C++17, `for_each` is
// not `constexpr`, or else clang would look into it anyway. Each element evaluates `slow()`, which goes through
// `table`.
//
// OPTION: std=c++17
//
// CHECK: ex::by_default O(count(v)) incomplete
// XFAIL: ex::by_default O(count(table)*count(v))
// CHECK: ex::by_copy O(count(v)) incomplete
// XFAIL: ex::by_copy O(count(table)*count(v))
//
// `none_of` is instantiated here, but it calls a `find_if` that is not. That is not seen.
//
// XFAIL: ex::through_another O(count(table)*count(v))
//
// control: the same without a declaration that it is instantiated elsewhere
//
// CHECK: ex::by_default_here O(count(table)*count(v)) complete
// CHECK: ex::by_copy_here O(count(table)*count(v)) complete

#include <algorithm>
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
template <class T> struct Set {
    void operator()(T &x, T y = slow()) const { x = y; }
};
template <class T> struct Item {
    T value;
    Item(Item const &from, T y = slow()) : value{from.value + y} {}
};
template <class T> struct Take {
    void operator()(Item<T> /*item*/) const {}
};
template <class T> struct Above {
    bool operator()(T x, T y = slow()) const { return x > y; }
};
using Places = std::vector<int>::iterator;
using Items = std::vector<Item<int>>::iterator;
} // namespace ex

extern template ex::Set<int> std::for_each(ex::Places, ex::Places, ex::Set<int>);
extern template ex::Take<int> std::for_each(ex::Items, ex::Items, ex::Take<int>);

template <> ex::Places std::find_if(ex::Places, ex::Places, ex::Above<int>); // defined in another file

namespace ex {
// these make the functions themselves, but not the default arguments
void set(int &x) { Set<int>{}(x, 1); }
Item<int> copy(Item<int> const &item) { return Item<int>{item, 1}; }
void take(Item<int> const &item) { Take<int>{}(Item<int>{item, 1}); }
bool above(int x) { return Above<int>{}(x, 1); }

void by_default(std::vector<int> &v) { std::for_each(v.begin(), v.end(), Set<int>{}); }
void by_copy(std::vector<Item<int>> &v) { std::for_each(v.begin(), v.end(), Take<int>{}); }
bool through_another(std::vector<int> &v) { return std::none_of(v.begin(), v.end(), Above<int>{}); }
void by_default_here(std::vector<long> &v) { std::for_each(v.begin(), v.end(), Set<long>{}); }
void by_copy_here(std::vector<Item<long>> &v) { std::for_each(v.begin(), v.end(), Take<long>{}); }
} // namespace ex
