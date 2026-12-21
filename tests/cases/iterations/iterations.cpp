// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// while/do loops that count their iterations are bounded by their cap: a compile-time constant folds into a number,
// otherwise the cap is the size symbol. Loops without a counter keep a placeholder (`iter@<line>`).
//
// CHECK: ex::converge_constant_cap O(1)
// CHECK: ex::converge_param_cap O(cap)
// CHECK: ex::count_up O(n)
// CHECK: ex::count_up_do O(n)
// CHECK: ex::use_cap O(1)
// CHECK: ex::converge_unbounded O(iter@N)
// CHECK: ex::run_at_least_once O(max_iter*size)
// CHECK: ex::tolerance_is_no_count O(iter@N)

namespace ex {
constexpr int max_iter = 5;

double converge_constant_cap(double tol) {
    double err = 1.0;
    int num_iter = 0;
    while (err > tol) {
        if (num_iter++ == max_iter + 1) {
            return -1.0;
        }
        err /= 2.0;
    }
    return err;
}

double converge_param_cap(double tol, int cap) {
    double err = 1.0;
    int num_iter = 0;
    while (err > tol) {
        if (num_iter++ == cap) {
            return -1.0;
        }
        err /= 2.0;
    }
    return err;
}

int count_up(int n) {
    int i = 0;
    while (i < n) {
        ++i;
    }
    return i;
}

int count_up_do(int n) {
    int i = 0;
    do {
        i += 1;
    } while (i < n);
    return i;
}

double use_cap(double tol) { return converge_param_cap(tol, 10); }

// no counter: the number of iterations depends on convergence only
double converge_unbounded(double tol) {
    double err = 1.0;
    while (err > tol) {
        err /= 2.0;
    }
    return err;
}
} // namespace ex

namespace ex {
// `num_iter == 0` only forces a first pass; the cap is the comparison that leaves the loop
void run_at_least_once(double err, double tol, int max_iter, int *v, int size) {
    int num_iter = 0;
    while (err > tol || num_iter == 0) {
        if (num_iter++ == max_iter) {
            return;
        }
        for (int i = 0; i < size; ++i) {
            v[i] += 1;
        }
    }
}

// a floating-point tolerance is never an iteration count
void tolerance_is_no_count(double err, double tol) {
    double steps = 0.0;
    while (err > tol) {
        steps += 1.0;
        if (steps < tol) {
            err /= 2.0;
        }
    }
}
} // namespace ex
