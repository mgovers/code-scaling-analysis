// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// In a template, a call with a qualifier (`this->Sink<T>::reserve(n)`) runs exactly the member of the class that the
// qualifier names. It is not virtual, and not a call to the member with the same name in the class of the object.
//
// `Sink::reserve` has one loop up to n, and the others call it once. `Sink::clear` does nothing.
//
// CHECK: ex::Sink::reserve O(n)
// CHECK: ex::Buffer::reserve O(n)
// CHECK: ex::Aliased::reserve O(n)
// CHECK: ex::qualified O(n)
// CHECK: ex::Buffer::clear O(1)
//
// The qualifier can also name the class itself. Its `fill` with two parameters has one loop, and an overrider in a
// derived class does not run. Without `this->`, that is not resolved, but it is no `std::fill` over the value either.
//
// CHECK: ex::Overloaded::explicit_object O(n)
// CHECK: ex::Overloaded::implicit_object O(unknown(fill))
//
// It is not known which function these run: the class is a template parameter, the member is somewhere in a base of the
// class, the class or only the member is specialized for some arguments, or the member is only declared.
//
// CHECK: ex::Mixin::reserve O(unknown(reserve))
// CHECK: ex::Inherited::reserve O(unknown(reserve))
// CHECK: ex::OfPartial::reserve O(unknown(reserve))
// CHECK: ex::OfExplicit::reserve O(unknown(reserve))
// CHECK: ex::OfMember::reserve O(unknown(reserve))
// CHECK: ex::OfMember::resize O(unknown(resize))
// CHECK: ex::OfDeclared::reserve O(unknown(ex::Declared::reserve))
//
// Two functions accept these arguments. The one with `T *` or `Item *` is linear, the one with `void *` is constant.
// The first is brought in with `using`, or only declared. Without a qualifier, that is not noticed yet.
//
// CHECK: ex::with_using O(unknown(merge))
// CHECK: ex::with_dependent_using O(unknown(merge))
// CHECK: ex::with_declared O(unknown(merge))
// XFAIL: ex::unqualified_with_using O(unknown(merge))
// XFAIL: ex::unqualified_with_declared O(unknown(merge))
//
// Controls: without a qualifier, it is the member of the class of the object. `Nested::reserve` has two loops up to n
// inside each other, and its class is final. `Endless::reserve` calls itself.
// CHECK: ex::unqualified O(n^2)
// CHECK: ex::Endless::reserve O(depth(reserve))
//
// Another member of the class with a specialized member is known, and so is a function if the ones from `using` do not
// accept the arguments.
//
// CHECK: ex::OfMember::clear O(1)
// CHECK: ex::using_does_not_fit O(n)

namespace ex {
template <typename T> struct Sink {
    virtual void reserve(int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
    virtual void clear() {}
};
template <typename T> struct Buffer : Sink<T> {
    void reserve(int n) override { this->Sink<T>::reserve(n); }
    void clear() override { this->Sink<T>::clear(); }
};
template <typename T> struct Aliased : Sink<T> {
    using Base = Sink<T>;
    void reserve(int n) override { this->Base::reserve(n); }
};

template <typename T> struct Nested final : Sink<T> {
    void reserve(int n) override {
        for (int i = 0; i < n; ++i) {
            for (int j = 0; j < n; ++j) {
            }
        }
    }
};
template <typename T> void qualified(Nested<T> &object, int n) { object.template Sink<T>::reserve(n); }
template <typename T> void unqualified(Nested<T> &object, int n) { object.reserve(n); }

template <typename T> struct Endless : Sink<T> {
    void reserve(int n) override { this->reserve(n); }
};

template <typename T> struct Overloaded {
    virtual void fill(T const &) {}
    virtual void fill(T const &, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
    void explicit_object(T &value, int n) { this->Overloaded::fill(value, n); }
    void implicit_object(T &value, int n) { Overloaded::fill(value, n); }
};

template <typename T> struct Mixin : T {
    void reserve(int n) { this->T::reserve(n); }
};

template <typename T> struct Between : Sink<T> {};
template <typename T> struct Inherited : Between<T> {
    void reserve(int n) override { this->Between<T>::reserve(n); }
};

template <typename T> struct Partial {
    void reserve(int) {}
};
template <typename T> struct Partial<T *> {
    void reserve(int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
};
template <typename T> struct OfPartial : Partial<T *> {
    void reserve(int n) { this->Partial<T *>::reserve(n); }
};

template <typename T> struct Explicit {
    void reserve(int) {}
};
template <> struct Explicit<int> {
    void reserve(int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
};
template <typename T> struct OfExplicit : Explicit<T> {
    void reserve(int n) { this->Explicit<T>::reserve(n); }
};

template <typename T> struct Member {
    void reserve(int) {}
    template <typename U> void resize(U) {}
    void clear() {}
};
template <> void Member<int>::reserve(int n) {
    for (int i = 0; i < n; ++i) {
    }
}
template <> template <typename U> void Member<int>::resize(U n) {
    for (U i = 0; i < n; ++i) {
    }
}
template <typename T> struct OfMember : Member<T> {
    void reserve(int n) { this->Member<T>::reserve(n); }
    void resize(int n) { this->Member<T>::resize(n); }
    void clear() { this->Member<T>::clear(); }
};

template <typename T> struct Declared {
    virtual void reserve(int n);
};
template <typename T> struct OfDeclared : Declared<T> {
    void reserve(int n) override { this->Declared<T>::reserve(n); }
};

struct Item {
    void merge(Item const *, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
};
struct Items : Item {
    using Item::merge;
    void merge(void const *, int) {}
    void merge(void const *, int, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
};
template <typename T> void with_using(Items &items, T *item, int n) { items.Items::merge(item, n); }
template <typename T> void unqualified_with_using(Items &items, T *item, int n) { items.merge(item, n); }
template <typename T> void using_does_not_fit(Items &items, T *item, int n) { items.Items::merge(item, 0, n); }

template <typename T> struct Part {
    void merge(T const *, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
};
template <typename T> struct Parts : Part<T> {
    using Part<T>::merge;
    void merge(void const *, int) {}
};
template <typename T> void with_dependent_using(Parts<T> &parts, T *part, int n) {
    parts.template Parts<T>::merge(part, n);
}

struct Remote {
    void merge(Item const *, int n);
    void merge(void const *, int) {}
};
template <typename T> void with_declared(Remote &remote, T *item, int n) { remote.Remote::merge(item, n); }
template <typename T> void unqualified_with_declared(Remote &remote, T *item, int n) { remote.merge(item, n); }
} // namespace ex
