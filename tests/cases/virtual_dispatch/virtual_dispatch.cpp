// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A call through a virtual function costs what its overriders cost (all of them: an upper bound).
//
// CHECK: ex::call_run O(m)
// CHECK: ex::call_through_pointer O(count(items))

#include <memory>
#include <vector>

namespace ex {
struct Solver {
    virtual ~Solver() = default;
    virtual void run(int n) = 0;
};

struct LinearSolver : Solver {
    void run(int n) override {
        for (int i = 0; i < n; ++i) {
        }
    }
};

void call_run(Solver &solver, int m) { solver.run(m); }

void call_through_pointer(std::unique_ptr<Solver> const &solver, std::vector<int> const &items) {
    solver->run(items.size());
}
} // namespace ex
