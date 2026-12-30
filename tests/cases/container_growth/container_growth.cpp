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
//
// These add elements:
//
// CHECK: ex::appends_range O(iter@N) incomplete
// CHECK: ex::adds_behind_pointer O(iter@N) incomplete
// CHECK: ex::adds_by_inserter O(count(w)*iter@N) incomplete
// CHECK: ex::adds_in_the_middle O(count(w)*iter@N) incomplete
// CHECK: ex::adds_by_key O(iter@N*log(count(m))) incomplete
// CHECK: ex::adds_by_range_algorithm O(iter@N) incomplete
// the inserter is another name for the vector, made before the loop
// XFAIL: ex::adds_by_kept_inserter O(iter@N)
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
// CHECK: ex::copies_into_pair O(count(v)) incomplete
// CHECK: ex::removes_some O(count(v)^2) complete
// CHECK: ex::sets_bits O(1) incomplete
// CHECK: ex::swaps_arrays O(1) incomplete
// this swaps two rows, and not the grid itself
// CHECK: ex::swaps_own_rows O(count(grid)) complete
// swapping what two pointers are at does not move them
// CHECK: ex::reverses O(last) complete
// what the constructor does with v is not followed, as in any other call
// CHECK: ex::passes_on O(count(v)) incomplete
// these visit v each time, which is not counted but listed
// CHECK: ex::reads_by_range_algorithm O(count(v)) incomplete
// CHECK: ex::sorts_by_range_algorithm O(count(v)) incomplete
// CHECK: ex::prints O(count(v)) incomplete
//
// The end of a list stays valid when the list grows, so a loop to an end from before can get elements that it adds.
// So can what gets the list in a way that lets it change, also if it is a constant member of another class:
//
// CHECK: ex::adds_by_const_member O(iter@N) incomplete
// CHECK: ex::adds_by_static_member O(iter@N) incomplete
// CHECK: ex::adds_by_lambda O(iter@N) incomplete
// CHECK: ex::adds_to_constant O(iter@N) incomplete
// a constant object can still have a reference to a list that is not one
// CHECK: ex::adds_to_held O(iter@N) incomplete
// CHECK: ex::adds_by_static_operator O(iter@N) incomplete
// CHECK: ex::adds_through_pointer O(iter@N) incomplete
// CHECK: ex::adds_to_pointee O(iter@N) incomplete
// what an operator of a class gives is not recognized as the list
// XFAIL: ex::adds_to_owned O(iter@N)
//
// controls: the function gets the list as a constant, or is one of the library that does not add elements
//
// CHECK: ex::passes_to_const_member O(count(l)) complete
// CHECK: ex::passes_constant O(count(l)) complete
// CHECK: ex::passes_to_lambda O(count(l)) complete
// CHECK: ex::passes_pointer_to_constant O(count(l)) complete
// CHECK: ex::passes_to_range_algorithm O(count(l)) incomplete
// CHECK: ex::prints_list O(count(l)) incomplete

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <print>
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
void adds_by_range_algorithm(std::vector<int> &v, std::vector<int> const &w) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::ranges::copy(w, std::back_inserter(v));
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
void copies_into_pair(std::vector<int> &v) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        auto const copy = std::make_pair(i, v);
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
    void swap(std::size_t i, std::size_t j) { std::swap(firsts[i], firsts[j]); }
};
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

struct Tool {
    void add(std::list<int> &l) const { l.push_back(1); }
    void add_to(std::list<int> *l) const { l->push_back(1); }
    static void add_static(std::list<int> &l) { l.push_back(1); }
    bool look(std::list<int> const &l) const { return l.empty(); }
    bool look_at(std::list<int> const *l) const { return l->empty(); }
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
struct Holder {
    std::list<int> &l;
};
void add_held(Holder const &holder) { holder.l.push_back(1); }
void adds_to_held(Holder const &holder) {
    auto const end = holder.l.end();
    for (auto it = holder.l.begin(); it != end; ++it) {
        add_held(holder);
    }
}
struct Add {
    static void operator()(std::list<int> &l, int const &x) { l.push_back(x); }
};
void adds_by_static_operator(Add const add, std::list<int> &l) {
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        add(l, 1);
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
void passes_pointer_to_constant(Tool const &tool, std::list<int> *l) {
    auto const end = l->end();
    for (auto it = l->begin(); it != end; ++it) {
        tool.look_at(l);
    }
}
void passes_to_range_algorithm(std::list<int> &l) {
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        std::ranges::replace(l, 1, 2);
    }
}
void prints_list(std::list<int> &l) {
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        std::println("{}", l);
    }
}
} // namespace ex
