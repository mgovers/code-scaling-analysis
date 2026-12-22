// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The analyzed code may use the word itself. A size that is what a function `unknown` returns is a size, like that of
// any other function, and a call to that function is only unknown if its body is not visible.
//
// CHECK: ex::by_function O(unknown(...))
// CHECK: ex::by_variable O(unknown)
// CHECK: ex::by_member O(unknown.size_)
// CHECK: ex::calls_declared O(unknown(other::unknown))
//
// names that are not only letters
// CHECK: ex::calls_object O(unknown(ex::Remote::operator()))
// CHECK: ex::calls_subscript O(unknown(ex::Remote::operator[]))
// CHECK: ex::calls_shift O(unknown(ex::operator<<))
// CHECK: ex::calls_template O(unknown(ex::Box::get))

namespace other {
void unknown();
}
namespace ex {
int unknown(int n) { return n; }
struct Sized {
    int size_;
};
void by_function(int n) {
    for (int i = 0; i < unknown(n); ++i) {
    }
}
void by_variable(int unknown) {
    for (int i = 0; i < unknown; ++i) {
    }
}
void by_member(Sized const &unknown) {
    for (int i = 0; i < unknown.size_; ++i) {
    }
}
void calls_declared() { other::unknown(); }

struct Remote {
    int operator()(int) const;
    int operator[](int) const;
};
Remote &operator<<(Remote &, int);
int calls_object(Remote const &r) { return r(1); }
int calls_subscript(Remote const &r) { return r[1]; }
void calls_shift(Remote &r) { r << 1; }
template <class T> struct Box {
    T get() const;
};
int calls_template(Box<int> const &a, Box<long> const &b) { return a.get() + static_cast<int>(b.get()); }
} // namespace ex
