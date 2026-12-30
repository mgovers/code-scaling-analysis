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
// this one leaves the size alone and visits v each time, but not every function of the library is known for that
// XFAIL: ex::reads_by_range_algorithm O(count(v)^2)

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <list>
#include <map>
#include <optional>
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
} // namespace ex
