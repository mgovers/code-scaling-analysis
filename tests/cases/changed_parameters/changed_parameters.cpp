// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A bound that depends on a parameter is only that of the argument if the function does not change the parameter.
// Otherwise it is not known, and gets the name of the parameter in that function: here that is m^2, or `g_size`, and
// not the argument.
//
// CHECK: ex::call_direct O(direct::k)
// CHECK: ex::call_via_local O(via_local::k)
// CHECK: ex::call_via_reference O(via_reference::k)
// CHECK: ex::call_via_pointer O(via_pointer::k)
// CHECK: ex::call_in_lambda O(in_lambda::k)
// CHECK: ex::call_default_size O(default_size::n)
// CHECK: ex::call_pointee O(pointee::p[...])
// CHECK: ex::call_member O(member::s.size)
// CHECK: ex::call_member_function O(member_function::s.size)
// CHECK: ex::call_handed_over O(handed_over::s.size)
//
// another container: a pointer that is reassigned, and a copy. Passing `small` by value copies it. The
// function also copies `large`, which is listed and not counted here.
//
// CHECK: ex::call_other_container O(count(*other_container::p))
// CHECK: ex::call_other_copy O(count(other_copy::v) + count(small)) incomplete
//
// controls: the parameter, or what is used of it, is only read
//
// CHECK: ex::call_only_read O(m)
// CHECK: ex::call_const_use O(s.size)
// CHECK: ex::call_other_member O(s.size)
// CHECK: ex::call_const_pointer O(m)
// CHECK: ex::call_new_element O(m)
//
// an iterator that moves stays in its container, and a container is still the same one with other elements
//
// CHECK: ex::call_moved_iterator O(count(v))
// CHECK: ex::call_new_elements O(count(v))

#include <algorithm>
#include <vector>

namespace ex {
int g_size;

struct Sized {
    int size;
    int other;
    int twice() const { return 2 * size; }
    void grow() { size *= size; }
};
int read(Sized const &s) { return s.size; }
void grow(Sized &s) { s.size *= s.size; }
int look(int const *p) { return *p; }

void direct(int k) {
    k *= k;
    for (int i = 0; i < k; ++i) {
    }
}
void call_direct(int m) { direct(m); }

void via_local(int k) {
    k *= k;
    int const n = k;
    for (int i = 0; i < n; ++i) {
    }
}
void call_via_local(int m) { via_local(m); }

void via_reference(int k) {
    int &r = k;
    r *= r;
    for (int i = 0; i < r; ++i) {
    }
}
void call_via_reference(int m) { via_reference(m); }

void via_pointer(int k) {
    int *p = &k;
    *p *= *p;
    for (int i = 0; i < k; ++i) {
    }
}
void call_via_pointer(int m) { via_pointer(m); }

void in_lambda(int k) {
    auto square = [&k] { k *= k; };
    square();
    for (int i = 0; i < k; ++i) {
    }
}
void call_in_lambda(int m) { in_lambda(m); }

void default_size(int n) {
    if (n < 0) {
        n = g_size;
    }
    int const count = n;
    for (int i = 0; i < count; ++i) {
    }
}
void call_default_size() { default_size(-1); }

void pointee(int *p, int k) {
    *p = k * k;
    int const n = p[0];
    for (int i = 0; i < n; ++i) {
    }
}
void call_pointee(int m) {
    int x = 0;
    pointee(&x, m);
}

void member(Sized s) {
    s.size = s.size * s.size;
    int const n = s.size;
    for (int i = 0; i < n; ++i) {
    }
}
void call_member(Sized const &s) { member(s); }

void member_function(Sized s) {
    s.grow();
    for (int i = 0; i < s.size; ++i) {
    }
}
void call_member_function(Sized const &s) { member_function(s); }

void handed_over(Sized s) {
    grow(s);
    for (int i = 0; i < s.size; ++i) {
    }
}
void call_handed_over(Sized const &s) { handed_over(s); }

void other_container(std::vector<int> const *p, std::vector<int> const *q) {
    p = q;
    auto const &r = *p;
    for (int x : r) {
        g_size = x;
    }
}
void call_other_container(std::vector<int> const &small, std::vector<int> const &large) {
    other_container(&small, &large);
}

void other_copy(std::vector<int> v, std::vector<int> const &w) {
    v = w;
    for (int x : v) {
        g_size = x;
    }
}
void call_other_copy(std::vector<int> const &small, std::vector<int> const &large) { other_copy(small, large); }

void only_read(int k) {
    int const n = k;
    int const m = std::max(k, 1);
    auto larger = [&k](int x) { return x > k; };
    g_size = larger(m) ? k : m;
    for (int i = 0; i < n; ++i) {
    }
}
void call_only_read(int m) { only_read(m); }

void const_use(Sized s) {
    g_size = read(s) + s.twice();
    for (int i = 0; i < s.size; ++i) {
    }
}
void call_const_use(Sized s) { const_use(s); }

void other_member(Sized s) {
    s.other = 0;
    for (int i = 0; i < s.size; ++i) {
    }
}
void call_other_member(Sized s) { other_member(s); }

void const_pointer(int k) {
    g_size = look(&k);
    for (int i = 0; i < k; ++i) {
    }
}
void call_const_pointer(int m) { const_pointer(m); }

void new_element(std::vector<int> &out, int k) {
    out.emplace_back(k);
    for (int i = 0; i < k; ++i) {
    }
}
void call_new_element(std::vector<int> &out, int m) { new_element(out, m); }

template <class It> void moved_iterator(It first, It last) {
    ++first;
    std::fill(first, last, 0);
}
void call_moved_iterator(std::vector<int> &v) { moved_iterator(v.begin(), v.end()); }

void new_elements(std::vector<int> &v) {
    v[0] = 0;
    for (int &x : v) {
        x = 1;
    }
    std::fill(v.data(), v.data() + v.size(), 0);
}
void call_new_elements(std::vector<int> &v) { new_elements(v); }
} // namespace ex
