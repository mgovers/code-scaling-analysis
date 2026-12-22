// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What a function pointer, a member pointer or a `std::function` calls is not known, and neither is it for a
// callable that an algorithm calls, unless its type tells. The result names the variable that is called.
//
// CHECK: ex::by_pointer O(n*unknown(ex::by_pointer::callback))
// CHECK: ex::by_member_pointer O(unknown(ex::by_member_pointer::function))
// CHECK: ex::by_table O(unknown(table[...]))
// CHECK: ex::by_function O(n*unknown(ex::by_function::callback))
// CHECK: ex::Holder::run O(unknown(ex::Holder::callback_))
// CHECK: ex::by_invoke O(unknown(std::invoke))
//
// One callable is not known, also if the other one is. The closure loops 3 times.
// CHECK: ex::function_and_constant O(unknown(ex::both::a))
// CHECK: ex::function_and_size O(big + unknown(ex::both::a))
//
// each element is passed to something that is not known
// CHECK: ex::each_by_pointer O(count(v)*unknown(ex::each_by_pointer::callback))
// CHECK: ex::each_by_function O(count(v)*unknown(ex::each_by_function::callback))
// CHECK: ex::each_by_declared O(count(v)*unknown(ex::declared))
// a comparison of a sort
// CHECK: ex::sorted_by_declared O(count(v)*log(count(v))*unknown(ex::less))
// which overrider runs depends on the element. Without an instance, `for_each` is matched by name.
// CHECK: ex::each_by_virtual O(count(v)*unknown(ex::Shape::draw)) incomplete
// for a template without an instance, what `+` calls is not known
// CHECK: ex::each_by_generic O(count(v)) incomplete
// these have a visible body, but its cost depends on what they are passed, which is not worked out
// CHECK: ex::each_row_by_name O(count(rows)*unknown(ex::clear_row))
// CHECK: ex::each_row_by_variable O(count(rows)*unknown(lambda@N))
// CHECK: ex::each_row_by_object O(count(rows)*unknown(ex::Clear::operator()))
// these have a visible body that calls something unknown whatever they are passed
// CHECK: ex::each_by_forwarding O(count(v)*unknown(ex::declared))
//
// controls: these are constant for each element
// CHECK: ex::each_by_constant O(count(v)) complete
// CHECK: ex::each_by_constant_variable O(count(v)) complete
// CHECK: ex::sorted_by_greater O(count(v)*log(count(v))) complete
// CHECK: ex::called_directly O(unknown(ex::declared))

#include <algorithm>
#include <functional>
#include <vector>

namespace ex {
void declared(int);
bool less(int, int);

void by_pointer(void (*callback)(int), int n) {
    for (int i = 0; i < n; ++i) {
        callback(i);
    }
}
struct Object {
    void f();
};
void by_member_pointer(Object &object, void (Object::*function)()) { (object.*function)(); }
void by_table(void (*const *table)(int), int i) { table[i](1); }
void by_function(std::function<void(int)> const &callback, int n) {
    for (int i = 0; i < n; ++i) {
        callback(i);
    }
}
class Holder {
  public:
    void run() { callback_(1); }

  private:
    std::function<void(int)> callback_;
};
void by_invoke(std::vector<int> &v) {
    std::invoke([&v] {
        for (int &x : v) {
            x = 0;
        }
    });
}

auto make(int k) {
    return [k] {
        for (int i = 0; i < k; ++i) {
        }
    };
}
template <class A, class B> void both(A const &a, B const &b) {
    a();
    b();
}
void function_and_constant(std::function<void()> const &f) { both(f, make(3)); }
void function_and_size(std::function<void()> const &f, int big) { both(f, make(big)); }

void each_by_pointer(std::vector<int> const &v, void (*callback)(int)) { std::for_each(v.begin(), v.end(), callback); }
void each_by_function(std::vector<int> const &v, std::function<void(int)> const &callback) {
    std::for_each(v.begin(), v.end(), callback);
}
void each_by_declared(std::vector<int> const &v) { std::for_each(v.begin(), v.end(), &declared); }
void sorted_by_declared(std::vector<int> &v) { std::sort(v.begin(), v.end(), less); }

void clear_row(std::vector<int> &row) {
    for (int &x : row) {
        x = 0;
    }
}
struct Clear {
    void operator()(std::vector<int> &row) const { clear_row(row); }
};
void each_row_by_name(std::vector<std::vector<int>> &rows) { std::for_each(rows.begin(), rows.end(), clear_row); }
void each_row_by_variable(std::vector<std::vector<int>> &rows) {
    auto clear = [](std::vector<int> &row) { clear_row(row); };
    std::for_each(rows.begin(), rows.end(), clear);
}
void each_row_by_object(std::vector<std::vector<int>> &rows) { std::for_each(rows.begin(), rows.end(), Clear{}); }
void forward(int x) { declared(x); }
void each_by_forwarding(std::vector<int> const &v) { std::for_each(v.begin(), v.end(), forward); }

struct Shape {
    virtual void draw() const {}
};
template <class T> void each_by_virtual(T const &v) { std::ranges::for_each(v, &Shape::draw); }
template <class T> void each_by_generic(std::vector<int> const &v, T const &y) {
    std::for_each(v.begin(), v.end(), [&y](auto x) { return x + y; });
}

void nothing(int) {}
void each_by_constant(std::vector<int> const &v) { std::for_each(v.begin(), v.end(), nothing); }
void each_by_constant_variable(std::vector<int> &v) {
    auto clear = [](int &x) { x = 0; };
    std::for_each(v.begin(), v.end(), clear);
}
void sorted_by_greater(std::vector<int> &v) { std::sort(v.begin(), v.end(), std::greater<>{}); }
void called_directly() {
    auto f = [](int x) { declared(x); };
    f(1);
}
} // namespace ex
