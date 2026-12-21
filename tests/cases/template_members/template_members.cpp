// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Gap G9: a member of a class template is reported as written (`ex::Solver::call`) next to its instantiation
// (`ex::Solver<int>::call`). The former is noise, and wrong where an overload cannot be resolved without the type.
//
// XFAIL: ex::Solver::call absent
// XFAIL: ex::Solver::work absent
//
// controls: the instantiation is reported, and so is a template that is never instantiated
// CHECK: ex::Solver<int>::call O(count(v))
// CHECK: ex::Unused::work O(count(v))

#include <vector>

namespace ex {
template <class T> struct Solver {
    void work(int) {}
    void work(std::vector<T> &v) {
        for (T &e : v) {
            e = 0;
        }
    }
    void call(std::vector<T> &v) { work(v); }
};

template <class T> struct Unused {
    void work(std::vector<T> &v) {
        for (T &e : v) {
            e = 0;
        }
    }
};

void use(std::vector<int> &v) { Solver<int>{}.call(v); }
} // namespace ex
