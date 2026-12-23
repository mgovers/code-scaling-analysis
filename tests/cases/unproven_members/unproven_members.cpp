// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// In a template, a call with a qualifier (`object.Base::run(x)`) is only resolved if it is proven which function runs.
// In each class here, one `run` is constant and another one has a loop, so that a wrong choice is too low. The
// arguments are pointers and numbers where possible, because passing those never costs anything (see
// qualified_arguments).
//
// Both functions can accept the arguments. The one with the loop has a parameter pack, C variadic arguments, an object
// parameter, or a default argument that is only written outside the class.
//
// CHECK: ex::call_pack O(unknown(run))
// CHECK: ex::call_variadic O(unknown(run))
// CHECK: ex::call_object_parameter O(unknown(run))
// CHECK: ex::call_default O(unknown(run))
//
// The number of arguments is not known. With one, `run` is constant, and with two, it has a loop.
//
// CHECK: ex::call_expanded O(unknown(run))
//
// Only one function accepts the arguments, but the call leaves out a default argument, which can cost something as
// well: `slow` has a loop over the data.
//
// CHECK: ex::walk_default O(unknown(walk))
// CHECK: ex::OfSlowDefault::call O(unknown(run))
//
// Operators and conversions. The assignment in `Row` does not accept a number. The one that runs is implicit and not
// declared in the template: it takes a `Row`, which is made of the number by a constructor with a loop. The conversion
// function of `Conversion<int>` has a loop, and another name than the one in the template.
//
// CHECK: ex::OfRow::assign O(unknown(operator=))
// CHECK: ex::OfConversion::convert O(unknown(operator type-parameter-0-0))
//
// The one with the loop is a specialization: of a member template in a class template or in another class, of a member
// of the class around the call, or of a class template inside another one.
//
// CHECK: ex::OfMemberTemplate::call O(unknown(run))
// CHECK: ex::call_member_template O(unknown(ex::Plain::run))
// CHECK: ex::Around::call O(unknown(run))
// CHECK: ex::Outer::call O(unknown(run))
//
// These only share the name of a standard algorithm. The first is declared without a body, the second is a member of a
// template parameter, and the third has a quadratic specialization.
//
// CHECK: ex::OfShape::copy O(unknown(ex::Shape::copy))
// CHECK: ex::OfParameter::sort O(unknown(sort))
// CHECK: ex::OfFiller::fill O(unknown(fill))
//
// Controls: in the same classes, only one `walk` accepts the arguments, and it is not specialized. It has one loop up
// to n. The other `walk` is constant.
//
// CHECK: ex::walk_pack O(n)
// CHECK: ex::walk_all_given O(n)
// CHECK: ex::OfMemberTemplate::call_walk O(n)
// CHECK: ex::walk_member_template O(n)
// CHECK: ex::Around::call_walk O(n)
//
// Control: a member that is called like an algorithm is analyzed, if it is known. It has two loops up to n inside each
// other.
//
// CHECK: ex::OfSquare::fill O(n^2)
//
// Controls: the members of a class of the standard library are known by name. Sorting a list takes n*log(n) steps for n
// elements, the others here go through it once, and `empty` and `size` are constant.
//
// CHECK: ex::List::in_order O(count(this)*log(count(this)))
// CHECK: ex::List::sort O(count(this)*log(count(this)))
// CHECK: ex::List::turn O(count(this))
// CHECK: ex::List::drop O(count(this))
// CHECK: ex::sort_list O(count(list)*log(count(list)))
// CHECK: ex::is_empty O(1)
// CHECK: ex::size_of O(1)

#include <cstddef>
#include <list>
#include <vector>

namespace ex {
struct Item {
    int size;
};

struct Pack {
    void run(void const *, void const *) {}
    template <typename... Args> void run(Args const *...args) {
        for (int i = 0; i < (args->size + ...); ++i) {
        }
    }
    template <typename Arg> void walk(Arg) {}
    void walk(void const *, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
};
struct OfPack : Pack {};
template <typename T> void call_pack(OfPack &object, T *a, T *b) { object.Pack::run(a, b); }
template <typename T> void walk_pack(OfPack &object, T *a, int n) { object.Pack::walk(a, n); }

struct Variadic {
    void run(void const *, void const *) {}
    void run(Item const *item, ...) {
        for (int i = 0; i < item->size; ++i) {
        }
    }
};
struct OfVariadic : Variadic {};
template <typename T> void call_variadic(OfVariadic &object, T *a, int n) { object.Variadic::run(a, n); }

struct ObjectParameter {
    void run(void const *) {}
    void run(this ObjectParameter &, Item const *item) {
        for (int i = 0; i < item->size; ++i) {
        }
    }
};
struct OfObjectParameter : ObjectParameter {};
template <typename T> void call_object_parameter(OfObjectParameter &object, T *a) { object.ObjectParameter::run(a); }

struct Default {
    void run(void const *, int) {}
    void run(Item const *, int n, int);
    void walk(void const *) {}
    void walk(void const *, int n, int);
};
void Default::run(Item const *, int n, int = 0) {
    for (int i = 0; i < n; ++i) {
    }
}
void Default::walk(void const *, int n, int = 0) {
    for (int i = 0; i < n; ++i) {
    }
}
struct OfDefault : Default {};
template <typename T> void call_default(OfDefault &object, T *a, int n) { object.Default::run(a, n); }
template <typename T> void walk_default(OfDefault &object, T *a, int n) { object.Default::walk(a, n); }
template <typename T> void walk_all_given(OfDefault &object, T *a, int n) { object.Default::walk(a, n, 0); }

inline int slow(std::vector<int> const &data) {
    int sum = 0;
    for (int x : data) {
        sum += x;
    }
    return sum;
}
inline std::vector<int> const numbers{1, 2, 3};
template <typename T> struct SlowDefault {
    void run(int /* n */ = slow(numbers)) {}
};
template <typename T> struct OfSlowDefault : SlowDefault<T> {
    void call() { this->SlowDefault<T>::run(); }
};

template <typename T> struct Row {
    int size = 0;
    Row() = default;
    Row(int n) {
        for (int i = 0; i < n; ++i) {
            ++size;
        }
    }
    void operator=(T *) {}
};
template <typename T> struct OfRow : Row<T> {
    void assign(int n) { this->Row<T>::operator=(n); }
};

template <typename T> struct Conversion {
    int size = 0;
    operator T() const { return T{}; }
};
template <> Conversion<int>::operator int() const {
    int sum = 0;
    for (int i = 0; i < size; ++i) {
        sum += i;
    }
    return sum;
}
template <typename T> struct OfConversion : Conversion<T> {
    T convert() const { return this->Conversion<T>::operator T(); }
};

struct Counted {
    void run(void const *) {}
    void run(void const *, Item const *item) {
        for (int i = 0; i < item->size; ++i) {
        }
    }
};
struct OfCounted : Counted {};
template <typename... Args> void call_expanded(OfCounted &object, Args *...args) { object.Counted::run(args...); }

template <typename T> struct MemberTemplate {
    template <typename U> void run(U) {}
    void walk() {}
    void walk(int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
};
template <> template <> void MemberTemplate<int>::run<int>(int n) {
    for (int i = 0; i < n; ++i) {
    }
}
template <typename T> struct OfMemberTemplate : MemberTemplate<T> {
    void call(int n) { this->MemberTemplate<T>::run(n); }
    void call_walk(int n) { this->MemberTemplate<T>::walk(n); }
};

struct Plain {
    template <typename U> void run(U const *, int) {}
    void walk(void const *) {}
    void walk(void const *, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
};
template <> void Plain::run<Item>(Item const *, int n) {
    for (int i = 0; i < n; ++i) {
    }
}
struct OfPlain : Plain {};
template <typename T> void call_member_template(OfPlain &object, T *a, int n) { object.Plain::run(a, n); }
template <typename T> void walk_member_template(OfPlain &object, T *a, int n) { object.Plain::walk(a, n); }

template <typename T> struct Around {
    void run(T const &) {}
    void run(T const &, int) {}
    void walk(T const &) {}
    void walk(T const &, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
    void call(T &a, int n) { this->Around::run(a, n); }
    void call_walk(T &a, int n) { this->Around::walk(a, n); }
};
template <> void Around<int>::run(int const &, int n) {
    for (int i = 0; i < n; ++i) {
    }
}

template <typename T> struct Outer {
    template <typename U> struct Inner {
        void run(U *, int) {}
    };
    template <typename U> struct OfInner : Inner<U> {};
    template <typename U> void call(OfInner<U> &object, U *a, int n) { object.template Inner<U>::run(a, n); }
};
template <> template <> struct Outer<int>::Inner<int> {
    void run(int *, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
};

template <typename T> struct Shape {
    void copy(T const &other);
};
template <typename T> struct OfShape : Shape<T> {
    void copy(T const &other) { this->Shape<T>::copy(other); }
};
template <typename T> struct OfParameter : T {
    void sort() { this->T::sort(); }
};
template <typename T> struct Filler {
    void fill(int) {}
};
template <> void Filler<int>::fill(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
        }
    }
}
template <typename T> struct OfFiller : Filler<T> {
    void fill(int n) { this->Filler<T>::fill(n); }
};
template <typename T> struct Square {
    void fill(int n) {
        for (int i = 0; i < n; ++i) {
            for (int j = 0; j < n; ++j) {
            }
        }
    }
};
template <typename T> struct OfSquare : Square<T> {
    void fill(int n) { this->Square<T>::fill(n); }
};

template <typename T> struct List : std::list<T> {
    void in_order() { this->std::list<T>::sort(); }
    void sort() { this->std::list<T>::sort(); }
    void turn() { this->std::list<T>::reverse(); }
    void drop(T const &value) { this->std::list<T>::remove(value); }
};
template <typename T> void sort_list(std::list<T> &list) { list.std::template list<T>::sort(); }
template <typename T> bool is_empty(std::list<T> const &list) { return list.std::template list<T>::empty(); }
template <typename T> std::size_t size_of(std::vector<T> const &v) { return v.std::template vector<T>::size(); }
} // namespace ex
