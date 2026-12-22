// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A call to a function that is only declared costs something, but nobody here can say what. It stands in the result as
// `unknown(<function>)`: the most that one call costs.
//
// CHECK: ex::once O(count(values) + unknown(ex::declared))
// CHECK: ex::in_loop O(n*unknown(ex::declared))
// CHECK: ex::in_two_loops O(m*n*unknown(ex::declared))
// CHECK: ex::through_callers O(m*n*unknown(ex::declared))
// CHECK: ex::by_operator O(n*unknown(ex::operator+))
// CHECK: ex::by_member O(unknown(ex::Remote::fetch))
// CHECK: ex::by_conversion O(unknown(ex::Remote::operator int))
// CHECK: ex::by_c_function O(n*unknown(strlen))
//
// every row once: a part times something is still summed over the parts
// CHECK: ex::per_entry O(rows + total(starts[...])*unknown(ex::declared))
// twice the same function is not a higher power of it
// CHECK: ex::twice O(unknown(ex::declared))
// as an argument, a default argument, an initializer of a member and in a condition that declares a variable
// CHECK: ex::as_argument O(unknown(ex::declared))
// CHECK: ex::as_default O(unknown(ex::declared))
// CHECK: ex::in_condition O(iter@N*unknown(ex::declared))
// the object that a function is called on, and what a call that is not known itself is given
// CHECK: ex::on_result O(unknown(ex::make_remote) + unknown(ex::Remote::fetch))
// what the compiler or its analysis does not look into
// CHECK: ex::by_assembly O(unknown(asm)) incomplete
// a jump back is a loop
// CHECK: ex::jumps_back O(iter@N*unknown(ex::declared))
//
// controls: what is not called, a function with a visible body, and a jump forward
// CHECK: ex::not_evaluated O(1) complete
// CHECK: ex::visible O(n) complete
// CHECK: ex::jumps_forward O(1) complete

#include <cstring>
#include <vector>

namespace ex {
int declared(int);
struct Remote {
    int fetch() const;
    operator int() const;
};
Remote operator+(Remote const &a, Remote const &b);

int once(std::vector<int> const &values) {
    int sum = declared(1);
    for (int value : values) {
        sum += value;
    }
    return sum;
}
int in_loop(int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        sum += declared(i);
    }
    return sum;
}
int in_two_loops(int n, int m) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < m; ++j) {
            sum += declared(j);
        }
    }
    return sum;
}
int through_callers(int n, int m) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        sum += in_loop(m);
    }
    return sum;
}
void by_operator(Remote const &a, Remote const &b, int n) {
    for (int i = 0; i < n; ++i) {
        a + b;
    }
}
Remote make_remote();
int on_result() { return make_remote().fetch(); }
int by_member(Remote const &r) { return r.fetch(); }
int by_conversion(Remote const &r) { return r; }
int by_c_function(char const *text, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        sum += static_cast<int>(std::strlen(text));
    }
    return sum;
}
int per_entry(int const *starts, int rows) {
    int sum = 0;
    for (int row = 0; row < rows; ++row) {
        for (int k = starts[row]; k < starts[row + 1]; ++k) {
            sum += declared(k);
        }
    }
    return sum;
}
int twice() { return declared(1) + declared(2); }

int same(int x) { return x; }
int as_argument() { return same(declared(1)); }
int with_default(int x = declared(1)) { return x; }
int as_default() { return with_default(); }
void in_condition() {
    while (int x = declared(1)) {
        same(x);
    }
}
void jumps_back() {
again:
    if (declared(1) > 0) {
        goto again;
    }
}

void by_assembly() { asm("rep movsb"); }

int not_evaluated() { return static_cast<int>(sizeof(declared(1))) + (noexcept(declared(1)) ? 1 : 0); }
int visible(int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        sum += same(i);
    }
    return sum;
}
int jumps_forward(int x) {
    if (x > 0) {
        goto end;
    }
    ++x;
end:
    return x;
}
} // namespace ex
