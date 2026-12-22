// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Constructors, destructors and iterators run without a call in the code. If their body is not visible they are
// unknown, like any other function. If it is, but depends on a size, they are as well: which size that is in the
// caller is not worked out.
//
// CHECK: ex::constructs O(n*unknown(ex::Opaque::Opaque))
// CHECK: ex::constructs_temporary O(unknown(ex::Opaque::Opaque))
// CHECK: ex::allocates O(unknown(ex::Opaque::Opaque))
// CHECK: ex::copies O(unknown(ex::Copied::Copied))
// CHECK: ex::copies_member O(unknown(ex::Copied::Copied))
// CHECK: ex::captures O(unknown(ex::Copied::Copied))
// CHECK: ex::passes O(unknown(ex::Copied::Copied))
// CHECK: ex::constructs_sized O(unknown(ex::Sized::Sized))
// CHECK: ex::destroys O(n*unknown(ex::Closed::~Closed))
// CHECK: ex::destroys_member O(unknown(ex::Closed::~Closed))
// CHECK: ex::destroys_base O(unknown(ex::Closed::~Closed))
// CHECK: ex::deletes O(unknown(ex::Closed::~Closed))
// CHECK: ex::inherits_constructor O(unknown(ex::Opaque::Opaque))
// CHECK: ex::allocates_itself O(unknown(ex::Pooled::operator new))
// CHECK: ex::frees_itself O(unknown(ex::Pooled::operator delete))
// CHECK: ex::allocates_many O(unknown(new int [...](...)))
// CHECK: ex::iterates O(count(tree)*unknown(ex::Tree::Iterator::operator++) + unknown(ex::Tree::begin))
//
// The elements that `{}` fills in are constructed like any other:
// CHECK: ex::declares_array O(unknown(ex::declared))
// CHECK: ex::fills_array O(unknown(ex::declared))
// CHECK: ex::fills_rest_of_array O(unknown(ex::declared))
// CHECK: ex::fills_standard_array O(unknown(ex::declared))
// CHECK: ex::fills_member O(unknown(ex::declared))
//
// in the constructor itself the size is known, also if it is used in an initializer
// CHECK: ex::Sized::Sized O(n)
// CHECK: ex::Initialized::Initialized O(n + unknown(ex::declared))
//
// controls: members that are set one by one, and nothing to do
// CHECK: ex::constructs_plain O(1) complete
// CHECK: ex::allocates_plain O(1) complete
// CHECK: ex::destroys_plain O(1) complete
// CHECK: ex::fills_plain O(1) complete

#include <array>
#include <cstddef>

namespace ex {
int declared(int);
struct Opaque {
    explicit Opaque(int);
};
struct Copied {
    Copied() = default;
    Copied(Copied const &);
};
struct Closed {
    ~Closed();
};
struct Sized {
    explicit Sized(int n) {
        for (int i = 0; i < n; ++i) {
            sum += i;
        }
    }
    int sum = 0;
};
int sum_to(int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        sum += i;
    }
    return sum;
}
struct Initialized {
    explicit Initialized(int n) : sum(sum_to(n)) {}
    int sum;
    int other = declared(1);
};

void constructs(int n) {
    for (int i = 0; i < n; ++i) {
        Opaque object{i};
    }
}
void constructs_temporary() { Opaque(1); }
Opaque *allocates() { return new Opaque(1); }
void copies(Copied const &original) { Copied copy = original; }
struct Owner {
    Copied member;
};
void copies_member(Owner const &original) { Owner copy = original; }
auto captures(Copied const &original) {
    return [original] { return &original; };
}
void take(Copied);
void take(Copied) {}
void passes(Copied const &original) { take(original); }
void constructs_sized(int n) { Sized object{n}; }
void destroys(int n) {
    for (int i = 0; i < n; ++i) {
        Closed object;
    }
}
struct Owning {
    Closed member;
};
void destroys_member() { Owning object; }
struct Derived : Closed {};
void destroys_base() { Derived object; }
struct Inheriting : Opaque {
    using Opaque::Opaque;
};
void inherits_constructor() { Inheriting object{1}; }
struct Pooled {
    static void *operator new(std::size_t size);
    static void operator delete(void *object);
};
Pooled *allocates_itself() { return new Pooled; }
void frees_itself(Pooled *object) { delete object; }
void deletes(Closed *object) { delete object; }
int *allocates_many(int n) { return new int[n](); }

struct Tree {
    struct Iterator {
        int operator*() const { return *at; }
        Iterator &operator++();
        bool operator!=(Iterator const &other) const { return at != other.at; }
        int const *at;
    };
    Iterator begin() const;
    Iterator end() const { return {nullptr}; }
};
int iterates(Tree const &tree) {
    int sum = 0;
    for (int x : tree) {
        sum += x;
    }
    return sum;
}

struct Plain {
    Plain(int x, int y) : a(x), b(y) {}
    ~Plain() { a = 0; }
    int a;
    int b;
};
void constructs_plain() { Plain object{1, 2}; }
int *allocates_plain(int n) { return new int[n]; }
void destroys_plain(Plain *object) { delete object; }

struct Heavy {
    Heavy() { x = declared(1); }
    int x;
};
void declares_array() { Heavy a[8]; }
void fills_array() { Heavy a[8]{}; }
void fills_rest_of_array(Heavy const &first) { Heavy a[8] = {first}; }
void fills_standard_array() { std::array<Heavy, 8> a{}; }
struct Table {
    Heavy rows[8] = {};
};
void fills_member() { Table table; }
void fills_plain() { int a[8] = {1}; }
} // namespace ex
