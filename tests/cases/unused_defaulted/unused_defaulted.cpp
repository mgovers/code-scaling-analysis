// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The compiler only writes the body of a defaulted function if something in the source file needs it. Without one, it
// is not known what the function runs. Here, comparing and copying are linear in the length of a vector, destroying a
// vector of numbers is constant, and what the functions of a template cost depends on the type `T`.
//
// CHECK: ex::Compared::operator== O(1) incomplete
// CHECK: ex::Ordered::operator<=> O(1) incomplete
// CHECK: ex::operator== O(1) incomplete
// CHECK: ex::Special::Special O(1) incomplete
// CHECK: ex::Special::operator= O(1) incomplete
// CHECK: ex::Special::~Special O(1) incomplete
//
// in a template, in an instance of which only the class is used, and defaulted outside the class
// CHECK: ex::Never::Never O(1) incomplete
// CHECK: ex::Box<std::vector<int>>::Box O(1) incomplete
// CHECK: ex::Outside::~Outside O(1) incomplete
//
// a destructor that is used, but only through a pointer to the base: the compiler does not write its body for that,
// because nothing makes an object of the class
// CHECK: ex::Derived::~Derived O(1) incomplete
// CHECK: ex::destroy O(unknown(ex::Derived::~Derived)) incomplete
//
// controls: a trivial function copies a fixed number of bytes or does nothing, a deleted one never runs, and one that
// is used has a body
//
// CHECK: ex::Trivial::Trivial O(1) complete
// CHECK: ex::Trivial::operator= O(1) complete
// CHECK: ex::Trivial::~Trivial O(1) complete
// CHECK: ex::Box<int>::Box O(1) complete
// CHECK: ex::Deleted::operator= O(1) complete
// CHECK: ex::Used::operator== O(1) complete

#include <compare>
#include <vector>

namespace ex {
struct Compared {
    std::vector<int> values;
    bool operator==(Compared const &) const = default;
};
struct Ordered {
    std::vector<int> values;
    auto operator<=>(Ordered const &) const = default;
};
struct Friendly {
    std::vector<int> values;
    friend bool operator==(Friendly const &, Friendly const &) = default;
};
struct Special {
    std::vector<int> values;
    Special(Special const &) = default;
    Special &operator=(Special const &) = default;
    ~Special() = default;
};

template <class T> struct Never {
    T value;
    Never(Never const &) = default;
};
template <class T> struct Box {
    T value;
    Box(Box const &) = default;
};
int size(Box<std::vector<int>> const &box) { return static_cast<int>(box.value.size()); }
int value(Box<int> const &box) { return box.value; }
template <class T> struct Outside {
    T value;
    ~Outside();
};
template <class T> Outside<T>::~Outside() = default;

struct Base {
    virtual ~Base() = default;
};
struct Derived : Base {
    std::vector<int> values;
    ~Derived() override = default;
};
void destroy(Base *object) { delete object; }

struct Trivial {
    int value;
    Trivial(Trivial const &) = default;
    Trivial &operator=(Trivial const &) = default;
    ~Trivial() = default;
};
struct Deleted {
    int &reference;
    std::vector<int> values;
    Deleted &operator=(Deleted const &) = default;
};
struct Used {
    int value;
    bool operator==(Used const &) const = default;
};
bool use(Used const &a, Used const &b) { return a == b; }
} // namespace ex
