// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Gap G1: the overrider of a virtual function is compiled in another source file (power-grid-model: MathSolver<sym> is
// instantiated in math_solver.cpp only, and called through MathSolverBase from model.cpp).
//
// OPTION: source=solver.cpp
//
// the call reaches Solver<int>::run, which visits every value once
// XFAIL: ex::call_solver O(count(values))
// XFAIL: ex::call_in_loop O(count(values)*n)
//
// control: the overrider itself is analyzed
// CHECK: ex::Solver<int>::run O(count(values))

#include "solver.hpp"

namespace ex {
void call_solver(SolverBase<int> &solver, std::vector<int> &values) { solver.run(values); }

void call_in_loop(SolverBase<int> &solver, std::vector<int> &values, int n) {
    for (int i = 0; i < n; ++i) {
        solver.run(values);
    }
}
} // namespace ex
