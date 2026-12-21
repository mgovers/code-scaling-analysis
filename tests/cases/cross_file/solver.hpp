// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <memory>
#include <vector>

namespace ex {
template <class T> struct SolverBase {
    virtual ~SolverBase() = default;
    virtual void run(std::vector<T> &values) = 0;
};

std::unique_ptr<SolverBase<int>> create_solver();
} // namespace ex
