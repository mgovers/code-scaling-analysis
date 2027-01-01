// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A function changes what a parameter says about the size of its loop, before that loop. The size is then not what the
// caller passes: it has the name of the parameter in the function, which stands for the changed value.
//
// Gap: `range_grown` adds n to the member that `end()` depends on, so its loop goes through z.n + b elements. The
// result is O(count(z)), without b.
//
// XFAIL: ex::call_range_grown O(count(range_grown::d))
//
// Gap: the size of an array in a cast is computed when the code runs, and this one subtracts n from p. The loop starts
// at the new p, which can be as low as -n, and runs 6 - p times. The result is O(1), as if p was not changed.
// The size itself is the old p + 1, so it is never too small.
//
// XFAIL: ex::lowered_in_type O(p)
//
// Controls: a loop that names the member itself, and the same change of p in a statement of its own.
//
// CHECK: ex::call_count_grown O(count_grown::d.n) complete
// CHECK: ex::lowered O(p) complete
//
// Controls: nothing changes before the loop. A parameter is taken as not negative, so the loop from p runs at most 6
// times.
//
// CHECK: ex::call_range_same O(count(z)) complete
// CHECK: ex::call_count_same O(z.n) complete
// CHECK: ex::only_read_in_type O(1) complete

namespace ex {
struct Part {
    int const *p;
    int n;
    int const *begin() const { return p; }
    int const *end() const { return p + n; }
};

int range_grown(Part &d, int n) {
    d.n += n;
    int s = 0;
    for (int v : d) {
        s += v;
    }
    return s;
}
int call_range_grown(Part &z, int b) { return range_grown(z, b); }

int count_grown(Part &d, int n) {
    d.n += n;
    int s = 0;
    for (int i = 0; i < d.n; ++i) {
        ++s;
    }
    return s;
}
int call_count_grown(Part &z, int b) { return count_grown(z, b); }

int range_same(Part &d, int n) {
    int s = n;
    for (int v : d) {
        s += v;
    }
    return s;
}
int call_range_same(Part &z, int b) { return range_same(z, b); }

int count_same(Part &d, int n) {
    int s = n;
    for (int i = 0; i < d.n; ++i) {
        ++s;
    }
    return s;
}
int call_count_same(Part &z, int b) { return count_same(z, b); }

void lowered_in_type(int p, int n, void *q) {
    (void)(int (*)[(p -= n) + n + 1]) q;
    for (int i = p; i < 6; ++i) {
    }
}
void lowered(int p, int n) {
    p -= n;
    for (int i = p; i < 6; ++i) {
    }
}
void only_read_in_type(int p, int n, void *q) {
    (void)(int (*)[(p - n) + n + 1]) q;
    for (int i = p; i < 6; ++i) {
    }
}
} // namespace ex
