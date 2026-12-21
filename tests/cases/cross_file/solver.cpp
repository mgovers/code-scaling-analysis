// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The only overrider of SolverBase::run: a template that is instantiated in this file only.

#include "solver.hpp"

namespace ex {
template <class T> struct Solver : SolverBase<T> {
    void run(std::vector<T> &values) override {
        for (T &value : values) {
            value = 0;
        }
    }
};

std::unique_ptr<SolverBase<int>> create_solver() { return std::make_unique<Solver<int>>(); }
} // namespace ex
