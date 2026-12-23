// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// In a template, a call that depends on a template parameter does not show whether it can change the counter of a loop.
// It keeps its n iterations only if all functions that can be called are known to leave the counter alone. All results
// are incomplete, like everything that depends on template parameters.
//
// `restart` sets the counter back to zero for `budget` times, so that there are about n * budget iterations. How often
// the others do that depends on what they are given, and can be without end. So n is too low for all of these: through
// a member function, a function of the same class, a free function, one of the library, and one that only has a
// constant that depends on `T`.
//
// CHECK: ex::by_member O(iter@N) incomplete
// CHECK: ex::by_pointer O(iter@N) incomplete
// CHECK: ex::Sink::by_own_member O(iter@N) incomplete
// CHECK: ex::by_free_function O(iter@N) incomplete
// CHECK: ex::by_library O(iter@N) incomplete
// CHECK: ex::by_known_function O(iter@N) incomplete
//
// `take` gets a value in general, but a reference for some arguments of the template. With three arguments, the
// overload of `add` that takes a reference is called. `store<int &>` gets a reference, although it says `U`.
//
// CHECK: ex::by_specialization O(iter@N) incomplete
// CHECK: ex::by_overload O(iter@N) incomplete
// CHECK: ex::by_explicit_reference O(iter@N) incomplete
//
// Without a call: a step back for `budget` times, and an assignment to one of two variables. That sets the counter to
// zero in every iteration if `first` is true, so that the loop does not end.
//
// CHECK: ex::by_step_back O(iter@N) incomplete
// CHECK: ex::by_choice O(iter@N) incomplete
//
// A function ends with a `return`, but not if there is an exception that is caught in the loop: `fail` sets the counter
// back and throws, for `budget` times.
//
// CHECK: ex::by_caught_return O(iter@N) incomplete
//
// The result does not say which operator is called, only that it can do anything.
//
// XFAIL: ex::by_operator O(iter@N) incomplete
//
// Controls: these cannot change the counter, so that there are n iterations. It is passed by value, by reference to
// const, to a function that only reads it, to the overload with two arguments that takes a value, and to a container,
// which does not say what it costs to add an element.
//
// CHECK: ex::by_value O(n) incomplete
// CHECK: ex::by_dependent_value O(n) incomplete
// CHECK: ex::by_constant_reference O(n) incomplete
// CHECK: ex::by_reader O(n) incomplete
// CHECK: ex::by_other_overload O(n) incomplete
// CHECK: ex::by_free_value O(n) incomplete
// CHECK: ex::by_container O(n*unknown(push_back)) incomplete
//
// Controls: as an index, in a sum, a comparison and a conversion, and in the last thing that the function does.
//
// CHECK: ex::by_reading O(n) incomplete
// CHECK: ex::by_return O(n) incomplete
//
// Of `call` and `run` nothing is known. The result says so, and that is also true for what they do to the counter: the
// n iterations are those of the loop as it is written.
//
// CHECK: ex::by_unknown_callable O(n*unknown(ex::by_unknown_callable::call)) incomplete
// CHECK: ex::by_unknown_member O(n*unknown(run)) incomplete

#include <utility>
#include <vector>

namespace ex {
template <typename T> struct Sink {
    int last = 0;
    void restart(int &i, int &budget) {
        if (budget > 0) {
            --budget;
            i = 0;
        }
    }
    void fail(int &i, int &budget) {
        if (budget > 0) {
            --budget;
            i = 0;
            throw budget;
        }
    }
    void by_own_member(T const &, int n, int budget) {
        for (int i = 0; i < n; ++i) {
            this->restart(i, budget);
        }
    }
    void add(int i, T const &) { last = i; }
    void add(int &i, T const &, int) { i = last; }
    void value(int i) { last = i; }
    void dependent_value(T value) { last = value; }
    void constant(int const &i) { last = i; }
    void read(int &i) { last = i; }
    void operator<<(int &i) { i = last; }
};
template <typename T> void by_member(Sink<T> &sink, int n, int budget) {
    for (int i = 0; i < n; ++i) {
        sink.restart(i, budget);
    }
}
template <typename T> void by_pointer(Sink<T> *sink, int n, int budget) {
    for (int i = 0; i < n; ++i) {
        sink->restart(i, budget);
    }
}

template <typename T> void set_back(T const &, int &i) { i = 0; }
template <typename T> void by_free_function(T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        set_back(value, i);
    }
}
template <typename T> void by_library(T value, int n) {
    for (int i = 0; i < n; ++i) {
        value = std::exchange(i, value);
    }
}
void divide(int &i, unsigned long by) { i = i / static_cast<int>(by); }
template <typename T> void by_known_function(int n) {
    for (int i = 0; i < n; ++i) {
        divide(i, sizeof(T));
    }
}

template <typename T> struct Special {
    void take(int) {}
};
template <> struct Special<int> {
    void take(int &i) { i = 0; }
};
template <typename T> void by_specialization(Special<T> &special, int n) {
    for (int i = 0; i < n; ++i) {
        special.take(i);
    }
}
template <typename T> void by_overload(Sink<T> &sink, T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        sink.add(i, value, 1);
    }
}
template <typename U, typename T> void store(U target, T const &) { target = 0; }
template <typename T> void by_explicit_reference(T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        store<int &>(i, value);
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
template <typename T> void by_choice(T other, int n, bool first) {
    for (int i = 0; i < n; ++i) {
        (first ? i : other) = 0;
    }
}
template <typename T> void by_caught_return(Sink<T> &sink, int n, int budget) {
    for (int i = 0; i < n; ++i) {
        try {
            return sink.fail(i, budget);
        } catch (...) {
        }
    }
}
template <typename T> void by_operator(Sink<T> &sink, int n) {
    for (int i = 0; i < n; ++i) {
        sink << i;
    }
}

template <typename T> void by_value(Sink<T> &sink, int n) {
    for (int i = 0; i < n; ++i) {
        sink.value(i);
    }
}
template <typename T> void by_dependent_value(Sink<T> &sink, int n) {
    for (int i = 0; i < n; ++i) {
        sink.dependent_value(i);
    }
}
template <typename T> void by_constant_reference(Sink<T> &sink, int n) {
    for (int i = 0; i < n; ++i) {
        sink.constant(i);
    }
}
template <typename T> void by_reader(Sink<T> &sink, int n) {
    for (int i = 0; i < n; ++i) {
        sink.read(i);
    }
}
template <typename T> void by_other_overload(Sink<T> &sink, T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        sink.add(i, value);
    }
}
template <typename T> void by_free_value(T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        store(i, value);
    }
}
template <typename T> void by_container(std::vector<T> &values, int n) {
    for (int i = 0; i < n; ++i) {
        values.push_back(i);
    }
}
template <typename T> T by_reading(T const *values, T factor, int n) {
    T sum = 0;
    for (int i = 0; i < n; ++i) {
        if (factor < i) {
            sum += values[i] * i + static_cast<T>(i) - T(i);
        }
    }
    return sum;
}
template <typename T> void by_return(Sink<T> &sink, int n, int last) {
    for (int i = 0; i < n; ++i) {
        if (i == last) {
            return sink.restart(i, last);
        }
    }
}
template <typename Call> void by_unknown_callable(Call call, int n) {
    for (int i = 0; i < n; ++i) {
        call(i);
    }
}
template <typename T> void by_unknown_member(T &object, int n) {
    for (int i = 0; i < n; ++i) {
        object.run(i);
    }
}
} // namespace ex
