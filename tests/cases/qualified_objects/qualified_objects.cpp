// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// In a template, a call with a qualifier (`object.Sink<T>::clear()`) does not show what it costs to reach the object,
// or what happens to the result. It is only resolved if both are proven to be nothing. All functions of `Sink` are
// constant, except for `walk`, which has one loop up to n.
//
// The operators `->` and `*` of `Checked` have a loop over the checks. A local object and the result of a call are not
// proven to be free.
//
// CHECK: ex::through_arrow O(unknown(clear))
// CHECK: ex::through_star O(unknown(clear))
// CHECK: ex::on_local O(unknown(clear))
// CHECK: ex::on_result O(unknown(clear))
//
// The result is converted by a constructor with a loop, copied, or destroyed by a destructor with a loop.
//
// CHECK: ex::Of::convert_result O(unknown(all))
// CHECK: ex::Of::pass_result O(unknown(all))
// CHECK: ex::Of::copy_result O(unknown(all))
// CHECK: ex::Of::return_result O(unknown(all))
// CHECK: ex::Of::destroy_result O(unknown(make))
//
// Controls: nothing is returned, and the object is `this`, a reference or a plain pointer.
//
// CHECK: ex::Of::on_this O(n)
// CHECK: ex::on_reference O(n)
// CHECK: ex::on_pointer O(n)

#include <vector>

namespace ex {
struct Sum {
    long value = 0;
    Sum(std::vector<int> const &v) {
        for (int x : v) {
            value += x;
        }
    }
};
inline void take(Sum const &) {}

inline std::vector<int> closed;
struct Closing {
    int size = 0;
    ~Closing() {
        for (int i = 0; i < size; ++i) {
            closed[i] = 0;
        }
    }
};

template <typename T> struct Sink {
    std::vector<int> items;
    void clear() {}
    void walk(int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
    std::vector<int> const &all() const { return items; }
    Closing make() const { return {}; }
};
template <typename T> struct Of : Sink<T> {
    void convert_result() { Sum sum = this->Sink<T>::all(); }
    void pass_result() { take(this->Sink<T>::all()); }
    void copy_result() { std::vector<int> mine = this->Sink<T>::all(); }
    std::vector<int> return_result() { return this->Sink<T>::all(); }
    void destroy_result() { this->Sink<T>::make(); }
    void on_this(int n) { this->Sink<T>::walk(n); }
};

template <typename T> struct Checked {
    T *target = nullptr;
    std::vector<int> checks;
    mutable int failed = 0;
    void check() const {
        for (int x : checks) {
            failed += x;
        }
    }
    T *operator->() const {
        check();
        return target;
    }
    T &operator*() const {
        check();
        return *target;
    }
};
template <typename T> void through_arrow(Checked<Of<T>> const &pointer) { pointer->template Sink<T>::clear(); }
template <typename T> void through_star(Checked<Of<T>> const &pointer) { (*pointer).template Sink<T>::clear(); }
template <typename T> void on_local() {
    Of<T> object;
    object.template Sink<T>::clear();
}
template <typename T> Of<T> &find(std::vector<Of<T>> &all) { return all.front(); }
template <typename T> void on_result(std::vector<Of<T>> &all) { find<T>(all).template Sink<T>::clear(); }
template <typename T> void on_reference(Of<T> &object, int n) { object.template Sink<T>::walk(n); }
template <typename T> void on_pointer(Of<T> *object, int n) { object->template Sink<T>::walk(n); }
} // namespace ex
