// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Known gap: in a template that is not instantiated, a loop keeps its n iterations although its body can change the
// counter in a way that depends on a template parameter. Without a template, such a loop is `iter@N`.
//
// `restart` is a member function that sets the counter back for the first `budget` calls, so that there are about
// n + budget iterations.
//
// XFAIL: ex::by_member O(iter@N) incomplete
//
// The overload of `add` with three arguments takes a reference and sets the counter to `last`, and `forward` takes a
// reference to any argument and sets it to zero. A `>>` can read any number into it, as that of a stream does. How
// often these loops run does not depend on `n` alone, and they may not end.
//
// XFAIL: ex::by_overload O(iter@N) incomplete
// XFAIL: ex::by_forwarding O(iter@N) incomplete
// XFAIL: ex::by_input O(iter@N) incomplete
//
// The counter has a type that depends on `T`, and goes one step back for `budget` times: about n + budget iterations.
//
// XFAIL: ex::by_step_back O(iter@N) incomplete
//
// Controls: these cannot change the counter. The overload of `add` with two arguments gets a copy, and `constant` a
// reference to const.
//
// CHECK: ex::by_other_overload O(n) incomplete
// CHECK: ex::by_constant_reference O(n) incomplete

namespace ex {
template <typename T> struct Sink {
    int last = 0;
    void restart(int &i, int &budget) {
        if (budget > 0) {
            --budget;
            i = 0;
        }
    }
    void add(int i, T const &) { last = i; }
    void add(int &i, T const &, int) { i = last; }
    void constant(int const &i) { last = i; }
};
template <typename T> void by_member(Sink<T> &sink, int n, int budget) {
    for (int i = 0; i < n; ++i) {
        sink.restart(i, budget);
    }
}
template <typename T> void by_overload(Sink<T> &sink, T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        sink.add(i, value, 1);
    }
}
template <typename T, typename U> void forward(T const &, U &&target) { target = 0; }
template <typename T> void by_forwarding(T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        forward(value, i);
    }
}
template <typename T> void by_input(T &in, int n) {
    for (int i = 0; i < n; ++i) {
        in >> i;
    }
}
template <typename T> void by_step_back(T n, int budget) {
    for (T i = 0; i < n; ++i) {
        if (budget > 0) {
            --budget;
            --i;
        }
    }
}
template <typename T> void by_other_overload(Sink<T> &sink, T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        sink.add(i, value);
    }
}
template <typename T> void by_constant_reference(Sink<T> &sink, int n) {
    for (int i = 0; i < n; ++i) {
        sink.constant(i);
    }
}
} // namespace ex
