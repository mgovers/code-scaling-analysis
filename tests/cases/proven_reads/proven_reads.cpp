// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The value of an argument may only be used if every use of the parameter is known to be a read; so may the first value
// of a local variable. Anything else counts as a change, whether or not it is recognized as one. What is left then is
// the name of the variable in its own function, which does not claim anything.
//
// a local variable that starts at 1 and becomes k^2 or k, in many spellings: never constant
//
// CHECK: ex::call_parentheses O(parentheses::n)
// CHECK: ex::call_macro O(macro::n)
// CHECK: ex::call_cast O(cast::n)
// CHECK: ex::call_address O(address::n)
// CHECK: ex::call_comma O(comma::n)
// CHECK: ex::call_constructed O(constructed::n)
// CHECK: ex::call_reference_wrapper O(reference_wrapper::n)
// CHECK: ex::call_moved O(moved::n)
// CHECK: ex::call_aggregate O(aggregate::n)
//
// a parameter that is changed through a pointer, a member, or as another member of a union
//
// CHECK: ex::call_pointee O(pointee::p[...])
// CHECK: ex::call_first_element O(first_element::p[...])
// CHECK: ex::call_member O(member::s->size)
// CHECK: ex::call_setter O(setter::s.size)
// CHECK: ex::call_binding O(binding::s.size)
// CHECK: ex::call_in_union O(in_union::u.a)
//
// a pointer inside an object: a copy or a constant of the object does not protect what it points to
//
// CHECK: ex::call_view O(view::v.n[...])
// CHECK: ex::call_constant_view O(constant_view::v.n[...])
// CHECK: ex::call_constant_cast O(constant_cast::p[...])
//
// a constant that is written after all: its `const` is cast away somewhere else in the function
//
// CHECK: ex::call_constant_reference O(constant_reference::n)
// CHECK: ex::call_constant_pointer O(constant_pointer::n)
// CHECK: ex::call_constant_c_cast O(constant_c_cast::n)
// CHECK: ex::call_constant_object O(constant_object::s.size)
//
// a copied container that gets another size is not the caller's any more; making the copy takes count(small), and
// count(w) if there are two
//
// CHECK: ex::call_resized O(count(resized::v) + count(small))
// CHECK: ex::call_swapped O(count(small) + count(swapped::v) + count(w))
// CHECK: ex::call_swapped_member O(count(small) + count(swapped_member::v) + count(w))
// CHECK: ex::call_appended O(count(appended::v) + count(small))
// CHECK: ex::call_resized_in_lambda O(count(resized_in_lambda::v) + count(small))
//
// nor are the rows of a copy, when one of them gets another size; the copy takes count(small) + total(small)
//
// CHECK: ex::call_resized_row O(count(small) + total(resized_row::v) + total(small))
//
// another element of a copy, or the elements of a copy that are written through an iterator
//
// CHECK: ex::call_filled O(count(v) + filled::v[...])
// CHECK: ex::call_pointer_moves O(count(*pointer_moves::p))
//
// an element that is changed is not a part of the range any more: n becomes its square for each of the elements
//
// CHECK: ex::changed_element O(count(values)*n)
// CHECK: ex::call_changed_element O(changed_element::n*count(values))
// here each row is copied first, with its old size: total(rows) together
// CHECK: ex::resized_element O(count(row)*count(rows) + total(rows))
//
// controls: reads of all kinds, after which the size is still that of the argument
//
// CHECK: ex::call_reads O(m)
// CHECK: ex::call_pointer_reads O(t->size)
// CHECK: ex::call_other_constant O(m)
// CHECK: ex::call_container_reads O(count(w)*log(count(w)))

#include <algorithm>
#include <functional>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

#define SET(variable, value) ((variable) = (value))

namespace ex {
int g_size;

struct Sized {
    int size;
    int other;
    void value(int k) { size = k; }
};
struct Counter {
    int &n;
    explicit Counter(int &counted) : n{counted} {}
    void add(int k) { n += k; }
};
struct Reference {
    int &n;
};
struct View {
    int *n;
};
union Union {
    int a;
    int b;
};

void parentheses(int k) {
    int n = 1;
    (n) = k * k;
    for (int i = 0; i < n; ++i) {
    }
}
void call_parentheses(int m) { parentheses(m); }

void macro(int k) {
    int n = 1;
    SET(n, k * k);
    for (int i = 0; i < n; ++i) {
    }
}
void call_macro(int m) { macro(m); }

void cast(int k) {
    int n = 1;
    (int &)n = k * k;
    for (int i = 0; i < n; ++i) {
    }
}
void call_cast(int m) { cast(m); }

void address(int k) {
    int n = 1;
    *(&n) = k * k;
    for (int i = 0; i < n; ++i) {
    }
}
void call_address(int m) { address(m); }

void comma(int k) {
    int n = 1;
    (g_size, n) = k * k;
    for (int i = 0; i < n; ++i) {
    }
}
void call_comma(int m) { comma(m); }

void constructed(int k) {
    int n = 1;
    std::optional<Counter> c;
    c.emplace(n);
    c->add(k);
    for (int i = 0; i < n; ++i) {
    }
}
void call_constructed(int m) { constructed(m); }

void reference_wrapper(int k) {
    int n = 1;
    std::vector<std::reference_wrapper<int>> r;
    r.emplace_back(n);
    r[0].get() = k * k;
    for (int i = 0; i < n; ++i) {
    }
}
void call_reference_wrapper(int m) { reference_wrapper(m); }

void moved(int k) {
    int n = 1;
    int &&r = std::move(n);
    r *= k;
    for (int i = 0; i < n; ++i) {
    }
}
void call_moved(int m) { moved(m); }

void aggregate(int k) {
    int n = 1;
    Reference r{n};
    r.n = k * k;
    for (int i = 0; i < n; ++i) {
    }
}
void call_aggregate(int m) { aggregate(m); }

void pointee(int *p) {
    (*p) *= (*p);
    for (int i = 0; i < p[0]; ++i) {
    }
}
void call_pointee(int m) { pointee(&m); }

void first_element(int *p) {
    *(p + 0) *= p[0];
    for (int i = 0; i < p[0]; ++i) {
    }
}
void call_first_element(int m) { first_element(&m); }

void member(Sized *s) {
    (*s).size *= (*s).size;
    for (int i = 0; i < s->size; ++i) {
    }
}
void call_member(Sized &s) { member(&s); }

void setter(Sized s, int k) {
    s.value(k * k);
    for (int i = 0; i < s.size; ++i) {
    }
}
void call_setter(Sized const &s, int m) { setter(s, m); }

void binding(Sized s, int k) {
    auto &[size, other] = s;
    size = k * k;
    for (int i = 0; i < s.size; ++i) {
    }
}
void call_binding(Sized const &s, int m) { binding(s, m); }

void in_union(Union u, int k) {
    u.b = k * k;
    for (int i = 0; i < u.a; ++i) {
    }
}
void call_in_union(Union u, int m) { in_union(u, m); }

void square(View v) { *v.n *= *v.n; }
void view(View v) {
    square(v);
    for (int i = 0; i < v.n[0]; ++i) {
    }
}
void call_view(View v) { view(v); }

void set(View const &v, int k) { *v.n = k; }
void constant_view(View const &v, int k) {
    set(v, k);
    for (int i = 0; i < v.n[0]; ++i) {
    }
}
void call_constant_view(View v, int m) { constant_view(v, m); }

void constant_cast(int const *p, int k) {
    *const_cast<int *>(p) = k;
    for (int i = 0; i < p[0]; ++i) {
    }
}
void call_constant_cast(int m, int k) { constant_cast(&m, k); }

void resized(std::vector<int> v, int n) {
    v.resize(n * n);
    for (int x : v) {
        g_size = x;
    }
}
void call_resized(std::vector<int> const &small, int m) { resized(small, m); }

void swapped(std::vector<int> v, std::vector<int> w) {
    std::swap(v, w);
    for (int x : v) {
        g_size = x;
    }
}
void call_swapped(std::vector<int> const &small, std::vector<int> const &w) { swapped(small, w); }

void swapped_member(std::vector<int> v, std::vector<int> w) {
    v.swap(w);
    for (int x : v) {
        g_size = x;
    }
}
void call_swapped_member(std::vector<int> const &small, std::vector<int> const &w) { swapped_member(small, w); }

void appended(std::vector<int> v, int n) {
    std::fill_n(std::back_inserter(v), n, 0);
    for (int x : v) {
        g_size = x;
    }
}
void call_appended(std::vector<int> const &small, int m) { appended(small, m); }

void resized_in_lambda(std::vector<int> v, int n) {
    auto grow = [&] { v.resize(n); };
    grow();
    for (int x : v) {
        g_size = x;
    }
}
void call_resized_in_lambda(std::vector<int> const &small, int m) { resized_in_lambda(small, m); }

void resized_row(std::vector<std::vector<int>> v, int k) {
    v[0].resize(k);
    for (auto const &row : v) {
        for (int x : row) {
            g_size = x;
        }
    }
}
void call_resized_row(std::vector<std::vector<int>> const &small, int m) { resized_row(small, m); }

void filled(std::vector<int> v, int k) {
    std::fill(v.begin(), v.end(), k * k);
    for (int i = 0; i < v[0]; ++i) {
    }
}
void call_filled(std::vector<int> const &v, int m) { filled(v, m); }

void pointer_moves(std::vector<int> const *p) {
    ++p;
    for (int x : *p) {
        g_size = x;
    }
}
void call_pointer_moves(std::vector<int> const *small) { pointer_moves(small); }

void changed_element(std::vector<int> const &values) {
    for (int n : values) {
        n *= n;
        for (int i = 0; i < n; ++i) {
        }
    }
}

void call_changed_element(std::vector<int> const &values) { changed_element(values); }

void resized_element(std::vector<std::vector<int>> const &rows, int k) {
    for (auto row : rows) {
        row.resize(k);
        for (int x : row) {
            g_size = x;
        }
    }
}

void reads(int k) {
    (void)k;
    std::vector<int> copies;
    copies.emplace_back(k);
    copies.push_back(std::max(k, 2));
    auto const is_small = [k](int x) { return x < k; };
    g_size = is_small(3) ? k : -k;
    g_size = static_cast<int>(sizeof(k)) + std::as_const(k);
    for (int i = 0; i < (k); ++i) {
    }
}
void call_reads(int m) { reads(m); }

void pointer_reads(Sized const *s) {
    if (s != nullptr && s->other > 0) {
        g_size = (*s).size + s[0].other;
    }
    for (int i = 0; i < s->size; ++i) {
    }
}
void call_pointer_reads(Sized const *t) { pointer_reads(t); }

void container_reads(std::vector<int> v) {
    if (!std::ranges::empty(v)) {
        std::sort(v.begin(), v.end());
        v[0] = v.back();
    }
    std::ranges::fill(v, static_cast<int>(std::size(v)));
    for (int x : v) {
        g_size = x;
    }
}
void call_container_reads(std::vector<int> const &w) { container_reads(w); }

void constant_reference(int k) {
    int n = 1;
    int const &r = n;
    const_cast<int &>(r) = k;
    for (int i = 0; i < n; ++i) {
    }
}
void call_constant_reference(int m) { constant_reference(m); }

void constant_pointer(int k) {
    int n = 1;
    int const *p = &n;
    *const_cast<int *>(p) = k;
    for (int i = 0; i < n; ++i) {
    }
}
void call_constant_pointer(int m) { constant_pointer(m); }

void constant_c_cast(int k) {
    int n = 1;
    int const &r = n;
    (int &)r = k;
    for (int i = 0; i < n; ++i) {
    }
}
void call_constant_c_cast(int m) { constant_c_cast(m); }

void constant_object(Sized s, int k) {
    Sized const &r = s;
    const_cast<Sized &>(r).size = k;
    for (int i = 0; i < s.size; ++i) {
    }
}
void call_constant_object(Sized t, int m) { constant_object(t, m); }

// what is cast is text, so it cannot be n
void other_constant(int n, char const *text) {
    int const &r = n;
    *const_cast<char *>(text) = 'x';
    for (int i = 0; i < r; ++i) {
    }
}
void call_other_constant(int m, char const *text) { other_constant(m, text); }
} // namespace ex
