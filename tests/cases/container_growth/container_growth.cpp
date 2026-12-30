// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A loop over a container that its body may make larger can run more often than the container has elements at the
// start. Then its size is not known. Everything that is not proven to keep a container or make it smaller counts as
// that.
//
// The other container can be larger, and so can each one after it:
//
// CHECK: ex::swaps O(iter@N) incomplete
// CHECK: ex::swaps_as_argument O(iter@N) incomplete
// CHECK: ex::swaps_by_function O(iter@N) incomplete
// CHECK: ex::swaps_by_function_object O(iter@N) incomplete
// CHECK: ex::swaps_behind_pointer O(iter@N) incomplete
// CHECK: ex::swaps_behind_unique_pointer O(iter@N) incomplete
// CHECK: ex::swaps_up_to_end_of_pointee O(iter@N) incomplete
// this swaps the ends themselves
// CHECK: ex::swaps_ends O(iter@N) incomplete
//
// These add elements:
//
// CHECK: ex::appends_range O(iter@N) incomplete
// CHECK: ex::adds_behind_pointer O(iter@N) incomplete
// CHECK: ex::adds_by_inserter O(count(w)*iter@N) incomplete
// CHECK: ex::adds_in_the_middle O(count(w)*iter@N) incomplete
// CHECK: ex::adds_by_key O(iter@N*log(count(m))) incomplete
// so it is unknown with another bound too, which a function can make larger
// CHECK: ex::adds_by_key_up_to O(iter@N*log(count(m))) incomplete
// CHECK: ex::adds_by_range_algorithm O(iter@N) incomplete
// CHECK: ex::adds_behind_unique_pointer O(iter@N) incomplete
//
// the type of an array of variable length, a compiler extension, is another one each time
// CHECK: ex::adds_to_length O(iter@N) incomplete
// the inserter is another name for the vector, made before the loop
// XFAIL: ex::adds_by_kept_inserter O(iter@N)
// these are not recognized as the same object
// XFAIL: ex::Stack::doubles O(iter@N)
// XFAIL: ex::assigns_pointee O(iter@N)
//
// controls: these only read the container, make it smaller, or change what is in it or another one
//
// CHECK: ex::reads O(count(v)) complete
// CHECK: ex::reads_in_optional O(count(v)) complete
// CHECK: ex::finds O(count(m)*log(count(m))) complete
// CHECK: ex::removes_last O(count(v)) complete
// CHECK: ex::clears O(count(v)) complete
// CHECK: ex::swaps_elements O(count(v)) complete
// CHECK: ex::adds_to_fixed_array O(1) complete
// CHECK: ex::adds_to_other_by_key O(count(v)*log(count(m))) complete
// CHECK: ex::removes_some O(count(v)^2) complete
// CHECK: ex::sets_bits O(1) incomplete
// CHECK: ex::swaps_arrays O(1) incomplete
// a member of another class can change what is in the object
// CHECK: ex::sets_own_rows O(count(grid)) complete
// CHECK: ex::swaps_own_rows O(count(grid)) complete
// CHECK: ex::Stack::fills O(most) complete
// CHECK: ex::adds_to_other_member O(count(shelf->full)) complete
// swapping what two pointers are at does not move them
// CHECK: ex::reverses O(last) complete
// CHECK: ex::reverses_texts O(last) complete
// CHECK: ex::selects_first O(count(v)) complete
// CHECK: ex::selects_first_of_list O(count(l)) complete
// CHECK: ex::swaps_own_rows_below O(n) complete
// CHECK: ex::reads_constant_member O(count(s)*log(count(s))) complete
// CHECK: ex::reads_as_constant O(count(v)) complete
// CHECK: ex::reads_larger O(count(v)) incomplete
// CHECK: ex::reads_other_part O(count(p.first)) complete
// the function gets a copy of the span
// CHECK: ex::reads_copy O(count(s)) incomplete
// another element than the one that the loop goes through
// CHECK: ex::counts_next O(count(ways[...])*log(count(ways[...]))) complete
// two rows of the same matrix, of which a name stands for the largest
// CHECK: ex::swaps_rows O(count(rows[...])) complete
// the end of a loop over a vector is kept, and what it is at goes with the swap
// CHECK: ex::swaps_in_range_loop O(count(v)) complete
// CHECK: ex::prints_arguments O(count(v)) incomplete
// CHECK: ex::refers O(count(v)) complete
// CHECK: ex::takes_address O(count(v)) complete
// what the constructor does with v is not followed, as in any other call
// CHECK: ex::passes_on O(count(v)) incomplete
// these visit v each time, which is not counted but listed
// CHECK: ex::reads_by_range_algorithm O(count(v)) incomplete
// sorting a list keeps its size, but can put more elements in front of an iterator
// XFAIL: ex::sorts_list O(count(l)^2*log(count(l)))
// CHECK: ex::sorts_by_range_algorithm O(count(v)) incomplete
// CHECK: ex::prints O(count(v)) incomplete
//
// Only the size at the start counts for an end that is kept from before, unless elements are added in front of it:
//
// CHECK: ex::swaps_before_kept_end O(count(v)) complete
// CHECK: ex::adds_to_constant O(iter@N) incomplete
// CHECK: ex::adds_to_value O(iter@N) incomplete
// CHECK: ex::adds_before_kept_end O(iter@N) incomplete
//
// The end of a list stays valid when the list grows. What a function does with the list is not seen if it is a constant
// or static member, or gets the list through a pointer:
//
// XFAIL: ex::adds_by_const_member O(iter@N)
// XFAIL: ex::adds_by_static_member O(iter@N)
// XFAIL: ex::adds_by_lambda O(iter@N)
// XFAIL: ex::adds_through_pointer O(iter@N)
// XFAIL: ex::adds_to_pointee O(iter@N)
// XFAIL: ex::adds_to_owned O(iter@N)
//
// controls: these functions only read the list
//
// CHECK: ex::passes_to_const_member O(count(l)) complete
// CHECK: ex::passes_constant O(count(l)) complete
// CHECK: ex::passes_to_lambda O(count(l)) complete
// CHECK: ex::passes_to_range_algorithm O(count(l)) incomplete

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <format>
#include <functional>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <print>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace ex {
void swaps(std::vector<int> &v, std::vector<int> &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        v.swap(w);
    }
}
void swaps_as_argument(std::vector<int> &v, std::vector<int> &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        w.swap(v);
    }
}
void swaps_by_function(std::vector<int> &v, std::vector<int> &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::swap(w, v);
    }
}
void swaps_by_function_object(std::vector<int> &v, std::vector<int> &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::ranges::swap(v, w);
    }
}
void swaps_behind_pointer(std::vector<int> *v, std::vector<int> *w) {
    for (std::size_t i = 0; i < v->size(); ++i) {
        std::swap(*v, *w);
    }
}
void swaps_behind_unique_pointer(std::unique_ptr<std::vector<int>> &v, std::unique_ptr<std::vector<int>> &w) {
    for (std::size_t i = 0; i < v->size(); ++i) {
        std::swap(*v, *w);
    }
}
void swaps_up_to_end_of_pointee(std::list<int> *l, std::list<int> *other) {
    for (auto it = l->begin(); it != l->end(); ++it) {
        std::swap(*l, *other);
    }
}
void swaps_ends(int const *first, int const *last, int const *other) {
    for (int const *p = first; p < last; ++p) {
        std::swap(last, other);
    }
}
void appends_range(std::vector<int> &v, std::vector<int> const &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        v.append_range(w);
    }
}
void adds_behind_pointer(std::list<int> *l) {
    for (int const x : *l) {
        l->push_back(x);
    }
}
void adds_by_inserter(std::vector<int> &v, std::vector<int> const &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::copy(w.begin(), w.end(), std::back_inserter(v));
    }
}
void adds_in_the_middle(std::vector<int> &v, std::vector<int> const &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::copy(w.begin(), w.end(), std::inserter(v, v.begin()));
    }
}
void adds_by_kept_inserter(std::vector<int> &v) {
    auto out = std::back_inserter(v);
    for (std::size_t i = 0; i < v.size(); ++i) {
        *out = 1;
    }
}
void adds_by_key(std::map<int, int> &m) {
    for (auto it = m.begin(); it != m.end(); ++it) {
        m[it->first + 1] = 0;
    }
}
void enlarge(std::size_t &n) { ++n; }
void adds_by_key_up_to(std::map<int, int> &m, std::size_t n) {
    for (std::size_t i = 0; i < m.size() && i < n; ++i) {
        m[0] = 1;
        enlarge(n);
    }
}
void adds_by_range_algorithm(std::vector<int> &v, std::vector<int> const &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::ranges::copy(w, std::back_inserter(v));
    }
}

void adds_behind_unique_pointer(std::unique_ptr<std::list<int>> &l) {
    for (int const x : *l) {
        l->push_back(x);
    }
}
void adds_to_length(int n) {
    for (std::size_t i = 0; i < sizeof(int[n]); ++i) {
        ++n;
    }
}

int reads(std::vector<int> &v) {
    int sum = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        sum += v[i] + v.at(i) + v.front() + v.back() + *v.data() + *v.begin();
    }
    return sum;
}
void reads_in_optional(std::optional<std::vector<int>> &v) {
    for (std::size_t i = 0; i < v->size(); ++i) {
        (*v)[i] = 0;
    }
}
int reads_by_range_algorithm(std::vector<int> &v) {
    int sum = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        sum += std::ranges::max(v);
    }
    return sum;
}
void sorts_by_range_algorithm(std::vector<int> &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::ranges::sort(v);
    }
}
void prints(std::vector<int> &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::println("{}", v);
    }
}
void removes_some(std::vector<int> &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::erase_if(v, [](int x) { return x < 0; });
    }
}
void sets_bits(std::bitset<64> &bits) {
    for (std::size_t i = 0; i < bits.size(); ++i) {
        bits.set(i);
    }
}
void swaps_arrays(std::array<int, 4> &a, std::array<int, 4> &b) {
    for (std::size_t i = 0; i < a.size(); ++i) {
        std::swap(a, b);
    }
}
struct Grid {
    std::vector<int> firsts;
    std::size_t size() const { return firsts.size(); }
    int const *begin() const { return firsts.data(); }
    void set(std::size_t i, int x) { firsts[i] = x; }
    void swap(std::size_t i, std::size_t j) { std::swap(firsts[i], firsts[j]); }
};
void sets_own_rows(Grid &grid) {
    for (std::size_t i = 0; i < grid.size(); ++i) {
        grid.set(i, 0);
    }
}
struct Stack : std::vector<int> {
    std::size_t most;
    void fills() {
        for (std::size_t i = 0; i < most; ++i) {
            push_back(0);
        }
    }
    void doubles() {
        for (std::size_t i = 0; i < size(); ++i) {
            push_back(0);
        }
    }
};
void assigns_pointee(std::vector<int> *v, std::vector<int> const *w) {
    for (std::size_t i = 0; i < v->size(); ++i) {
        *v = *w;
    }
}
struct Shelf {
    std::vector<int> *full;
    std::vector<int> copy;
};
void adds_to_other_member(Shelf *shelf) {
    for (std::size_t i = 0; i < shelf->full->size(); ++i) {
        shelf->copy.push_back(1);
    }
}
void swaps_own_rows(Grid &grid) {
    for (std::size_t i = 0; i < grid.size(); ++i) {
        grid.swap(i, 0);
    }
}
void reverses(int *first, int *last) {
    while (first < last) {
        std::swap(*first, *last);
        ++first;
        --last;
    }
}
void reverses_texts(std::string *first, std::string *last) {
    while (first < last) {
        std::swap(*first, *last);
        ++first;
        --last;
    }
}
void selects_first(std::vector<std::string> &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::swap(v[i], *v.begin());
    }
}
void selects_first_of_list(std::list<std::string> &l) {
    for (auto it = l.begin(); it != l.end(); ++it) {
        std::swap(*it, *l.begin());
    }
}
void swaps_own_rows_below(Grid &grid, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
        grid.swap(i, n);
    }
}
void reads_constant_member(std::set<int> &s) {
    for (std::size_t i = 0; i < s.size(); ++i) {
        s.contains(1);
    }
}
int reads_as_constant(std::vector<int> &v) {
    int sum = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        sum += std::as_const(v)[i];
    }
    return sum;
}
int reads_larger(std::vector<int> &v, std::vector<int> &w) {
    int sum = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        sum += std::max(v, w)[i];
    }
    return sum;
}
int reads_other_part(std::pair<std::vector<int>, int> &p) {
    int sum = 0;
    for (std::size_t i = 0; i < p.first.size(); ++i) {
        sum += std::get<1>(p);
    }
    return sum;
}
void reads_copy(std::span<int> s) {
    for (std::size_t i = 0; i < s.size(); ++i) {
        auto const bytes = std::as_bytes(s);
    }
}
void counts_next(std::vector<std::map<int, int>> &ways, std::size_t i) {
    for (auto const &[sum, count] : ways[i]) {
        ways[i + 1][sum] += count;
    }
}
void swaps_rows(std::vector<std::vector<int>> &rows, std::size_t row) {
    for (std::size_t i = 0; i < rows[0].size(); ++i) {
        std::swap(rows[0], rows[row]);
        rows[0].swap(rows[row]);
    }
}
void swaps_in_range_loop(std::vector<int> &v, std::vector<int> &w) {
    for (int const x : v) {
        v.swap(w);
    }
}
void sorts_list(std::list<int> &l) {
    for (std::size_t i = 0; i < l.size(); ++i) {
        l.sort();
    }
}
void prints_arguments(std::vector<int> &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        auto const text = std::vformat("{}", std::make_format_args(v));
    }
}
void refers(std::vector<int> &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        auto const other = std::ref(v);
    }
}
void takes_address(std::vector<int> &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        auto const *other = std::addressof(v);
    }
}
struct Task {
    explicit Task(std::vector<int> const &v) : size(v.size()) {}
    std::size_t size;
};
void passes_on(std::vector<int> &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        auto const task = std::make_unique<Task>(v);
    }
}
void finds(std::map<int, int> &m) {
    for (std::size_t i = 0; i < m.size(); ++i) {
        m.find(1)->second = 0;
    }
}
void removes_last(std::vector<int> &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        v.pop_back();
    }
}
void clears(std::vector<int> &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        v.clear();
    }
}
void swaps_elements(std::vector<int> &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::swap(v[i], v[0]);
    }
}
void adds_to_fixed_array() {
    std::vector<int> rows[4];
    for (std::size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i) {
        rows[i].push_back(1);
    }
}
void adds_to_other_by_key(std::vector<int> const &v, std::map<int, int> &m) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        m[v[i]] = 0;
    }
}

void swaps_before_kept_end(std::vector<int> &v, std::vector<int> &w) {
    auto const end = v.end();
    for (auto it = v.begin(); it != end; ++it) {
        v.swap(w);
    }
}
struct Tool {
    void add(std::list<int> &l) const { l.push_back(1); }
    void add_to(std::list<int> *l) const { l->push_back(1); }
    static void add_static(std::list<int> &l) { l.push_back(1); }
    bool look(std::list<int> const &l) const { return l.empty(); }
};
void adds_by_const_member(Tool const &tool, std::list<int> &l) {
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        tool.add(l);
    }
}
void adds_by_static_member(std::list<int> &l) {
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        Tool::add_static(l);
    }
}
void adds_by_lambda(std::list<int> &l) {
    auto const add = [](std::list<int> &list) { list.push_back(1); };
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        add(l);
    }
}
void adds_to_constant(std::list<int> const &l) {
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        const_cast<std::list<int> &>(l).push_back(1);
    }
}
void adds_to_value(std::optional<std::list<int>> &l) {
    auto const end = l->end();
    for (auto it = l->begin(); it != end; ++it) {
        l.value().push_back(*it);
    }
}
void adds_before_kept_end(std::unique_ptr<std::list<int>> &l) {
    auto const end = l->end();
    for (auto it = l->begin(); it != end; ++it) {
        l->push_back(1);
    }
}
void adds_to_owned(Tool const &tool, std::unique_ptr<std::list<int>> &l) {
    auto const end = l->end();
    for (auto it = l->begin(); it != end; ++it) {
        tool.add(*l);
    }
}
void adds_through_pointer(Tool const &tool, std::list<int> *l) {
    auto const end = l->end();
    for (auto it = l->begin(); it != end; ++it) {
        tool.add_to(l);
    }
}
void adds_to_pointee(Tool const &tool, std::list<int> *l) {
    auto const end = l->end();
    for (auto it = l->begin(); it != end; ++it) {
        tool.add(*l);
    }
}
void passes_to_const_member(Tool const &tool, std::list<int> &l) {
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        tool.look(l);
    }
}
void passes_constant(Tool const &tool, std::list<int> const &l) {
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        tool.look(l);
    }
}
void passes_to_lambda(std::list<int> &l) {
    auto const look = [](auto const &list) { return list.empty(); };
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        look(l);
    }
}
void passes_to_range_algorithm(std::list<int> &l) {
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        std::ranges::replace(l, 1, 2);
    }
}
} // namespace ex
