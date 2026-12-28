// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Comparators of a library that is used as a system library, as with -isystem, but that is not the standard library.
#pragma once
#pragma GCC system_header

#include <exception>
#include <set>

namespace library {
struct Compares {
    bool operator()(int a, int b) const { return a > b; }
};
template <class T> struct InArray {
    bool operator()(int a, int b) const {
        T values[4] = {};
        return a + values[0].value < b;
    }
};
template <class T> struct InBinding {
    bool operator()(int a, int b) const {
        auto [x, y] = T{};
        return a + x < b + y;
    }
};
template <class T> struct InCheck {
    bool operator()(int a, int b) const {
        if (a < 0) {
            T::fail();
        }
        return a < b;
    }
};
struct Base {
    virtual ~Base() = default;
    virtual int value(int x) const = 0;
};
template <class T> struct InOverride {
    T object;
    bool operator()(int a, int b) const {
        Base const &base = object;
        return base.value(a) < b;
    }
};
inline int size = 10;
inline void clean(int *x) {
    for (int i = 0; i < size; ++i) {
        *x += i;
    }
}
struct AtEndOfScope {
    bool operator()(int a, int b) const {
        __attribute__((cleanup(clean))) int x = a;
        return x < b;
    }
};
template <class T> struct InHandler {
    bool operator()(int a, int b) const {
        try {
            check(a);
        } catch (T t) {
            return false;
        }
        return a < b;
    }
    static void check(int a) {
        if (a < 0) {
            throw T{};
        }
    }
};
template <class T> struct InThrow {
    bool operator()(int a, int b) const {
        try {
            if (a < 0) {
                throw T{};
            }
        } catch (T const &) {
            return true;
        }
        return a < b;
    }
};
template <class T> struct InNestedThrow {
    T object;
    bool operator()(int a, int b) const {
        try {
            if (a < 0) {
                std::throw_with_nested(object);
            }
        } catch (...) {
            return true;
        }
        return a < b;
    }
};
struct InAssembly {
    bool operator()(int a, int b) const {
        __asm__ volatile("nop");
        return a < b;
    }
};
struct WithLoop {
    bool operator()(int a, int b) const {
        while (a > 9 && b > 9) {
            a /= 10;
            b /= 10;
        }
        return a < b;
    }
};
struct WithJump {
    bool operator()(int a, int b) const {
    again:
        if (a > 9 && b > 9) {
            a /= 10;
            b /= 10;
            goto again;
        }
        return a < b;
    }
};
struct WithRecursion {
    static int digits(int x) { return x < 10 ? 1 : 1 + digits(x / 10); }
    bool operator()(int a, int b) const { return digits(a) < digits(b); }
};
struct WithOtherSet {
    std::set<int> const *first = nullptr;
    bool operator()(int a, int b) const { return first->count(a) < first->count(b); }
};
} // namespace library
