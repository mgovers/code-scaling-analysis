// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A name of a local object is only replaced by what the object was initialized with if it still stands for that, with
// the same size, wherever it is used. Otherwise the result has the name of the local object itself: a caller sees it as
// `function::name`, and in a loop it is a product instead of a total.
//
// A reference to a temporary object is the only name of it. Here it is changed: to a + b in the caller, and to
// `p[i] + n` in the loop.
// CHECK: ex::call_written O(written::e)
//
// Gap: what `pick` gives has no name that stays right in the loop. The result says that it does not know it.
// XFAIL: ex::written_in_loop O(n*pick(...))
// CHECK: ex::written_in_loop O(iter@N*n) incomplete
//
// A lambda that captures a reference by value has an object of its own, with n elements more than d.
// CHECK: ex::call_captured O(count(captured::x))
//
// A constant copy can still change: in a `mutable` member, also of a member, a base or an element, or if it has a copy
// of its own of what a pointer leads to. Each x has n elements more than what it is a copy of.
// CHECK: ex::call_grown O(count(grown::x))
// CHECK: ex::call_grown_member O(count(grown_member::x.inner))
// CHECK: ex::call_grown_base O(count(grown_base::x))
// CHECK: ex::call_grown_element O(count(grown_element::x[...]))
// CHECK: ex::call_grown_mapped O(count(z) + total(grown_mapped::x[...].second))
// CHECK: ex::call_grown_array O(count(grown_array::x.parts[...]))
// CHECK: ex::call_grown_elements O(count(z) + total(grown_elements::x))
// CHECK: ex::call_deep O(count(deep::x))
// CHECK: ex::grown_in_loop O(count(r)*count(same(...)))
//
// A copy constructor of its own can do anything: this copy of a reader starts at the first element again, and one of a
// `Padded` has n + extra. Gap: if it does copy what it gets, z.n is right too, but that is not looked at.
// CHECK: ex::call_rewind O(count(rewind::x))
// CHECK: ex::call_padded O(padded::x.inner.n)
// XFAIL: ex::call_own_copy O(z.n)
// So can a move constructor of its own: this one starts at the first element again.
// CHECK: ex::call_moved O(count(moved::x))
//
// Gap: the constructor template of `Piece` wins for an object that is moved and not constant, and makes n * n elements.
// The result is O(count(z.in)), as if it was copied.
// XFAIL: ex::call_taken O(count(taken::x.in))
//
// A copy of an object of a derived class is not one: z can be a `Single`, of which count(z) is 1, but x has n elements.
// CHECK: ex::call_shape O(count(shape::x))
//
// Gap: an element of a vector is exactly a `Shape`, and so is its copy, but that is not looked at. It is a product.
// XFAIL: ex::shapes_in_loop O(n + total(same(...)))
//
// A `static` variable keeps the value of the first call, which is `big`, or the first row.
// CHECK: ex::call_first O(big + first::m*small)
// CHECK: ex::first_row O(count(same(...))*n)
// One that is not constant can also be changed by a class in the function: m is 5 + n here.
// CHECK: ex::call_local_class O(local_class::m)
// CHECK: ex::call_local_class_reference O(local_class_reference::m)
//
// The base class has other elements than the object: `all`, and not `own`.
// CHECK: ex::call_base O(count(base::x))
// CHECK: ex::call_base_pointer O(count(*base_pointer::x))
// CHECK: ex::call_sliced O(count(sliced::x))
// CHECK: ex::base_in_loop O(count(same(...))*n)
//
// `Squares` has the square of the number of elements that it is made from.
// CHECK: ex::converted_in_loop O(count(same(...))*n)
//
// `Two` converts itself to its other row.
// CHECK: ex::call_other_row O(count(other_row::x))
//
// Gap: `grow` casts away the `const` of what it gets, so m is a + b, and 1 + big for a pointer. The results are O(a)
// and O(1).
//
// XFAIL: ex::call_cast_away O(cast_away::m)
// XFAIL: ex::call_cast_away_pointer O(cast_away_pointer::m)
//
// Gap: names leave out casts, so this seems to be about the elements of `All`.
// XFAIL: ex::call_cast O(count(cast::x))
//
// Controls: these names do stand for what they were initialized with.
// CHECK: ex::call_constant O(a) complete
// CHECK: ex::call_unchanged O(a) complete
// CHECK: ex::call_temporary O(a) complete
// CHECK: ex::call_row O(count(z)) complete
// CHECK: ex::call_copy O(count(z))
// CHECK: ex::call_resource_copy O(count(z))
// CHECK: ex::call_numbers O(count(z))
// CHECK: ex::call_functions O(count(z))
// CHECK: ex::call_view O(count(z)) complete
// CHECK: ex::call_nested_copy O(count(z) + total(z))
// CHECK: ex::call_nested_sets O(count(z) + total(z))
// CHECK: ex::sets_in_loop O(count(r[...])*n + total(same(...)))
// CHECK: ex::call_table O(count(z.values))
// CHECK: ex::call_pointer O(count(*z))
// CHECK: ex::call_same_object O(count(z)) complete
// CHECK: ex::call_shared O(count(shared)) complete
// CHECK: ex::call_fixed O(small) complete
// CHECK: ex::call_read_by_lambda O(a) complete
// A pointer that is not constant keeps its own name for a caller, so this is a product.
// CHECK: ex::call_with_rows O(count(*by_pointer::x)*n) complete
// CHECK: ex::row_in_loop O(n + total(same(...))) complete
// CHECK: ex::copy_in_loop O(count(r[...])*n + total(same(...))) complete
// CHECK: ex::number_in_loop O(n + total(pick(...))) complete

#include <complex>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <memory_resource>
#include <ranges>
#include <set>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace ex {
using Row = std::vector<int>;
using Rows = std::vector<Row>;

long const &pick(long const &e, int) { return e; }
template <class T> T const &same(T const &x, int) { return x; }

int written(int q, int n) {
    long &&e = q;
    e += n;
    int s = 0;
    for (int k = 0; k < e; ++k) {
        ++s;
    }
    return s;
}
int call_written(int a, int b) { return written(a, b); }

int written_in_loop(Row const &p, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        long &&e = p[i];
        e += n;
        for (int k = 0; k < pick(e, i); ++k) {
            ++s;
        }
    }
    return s;
}

// The elements from `p` on, of which a constant object can show more
struct Growing {
    int const *p;
    mutable int n;
    int const *begin() const { return p; }
    int const *end() const { return p + n; }
};
struct Holder {
    Growing inner;
};
struct Derived : Growing {};

int grown(Growing const &d, int n) {
    Growing const x = d;
    x.n += n;
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_grown(Growing const &z, int b) { return grown(z, b); }

int grown_member(Holder const &d, int n) {
    Holder const x = d;
    x.inner.n += n;
    int s = 0;
    for (int v : x.inner) {
        s += v;
    }
    return s;
}
int call_grown_member(Holder const &z, int b) { return grown_member(z, b); }

int grown_base(Derived const &d, int n) {
    Derived const x = d;
    x.n += n;
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_grown_base(Derived const &z, int b) { return grown_base(z, b); }

int grown_element(std::vector<Growing> const &d, int n) {
    std::vector<Growing> const x = d;
    x[0].n += n;
    int s = 0;
    for (int v : x[0]) {
        s += v;
    }
    return s;
}
int call_grown_element(std::vector<Growing> const &z, int b) { return grown_element(z, b); }

int grown_mapped(std::map<int, Growing> const &d, int n) {
    std::map<int, Growing> const x = d;
    x.begin()->second.n += n;
    int s = 0;
    for (auto const &row : x) {
        for (int v : row.second) {
            s += v;
        }
    }
    return s;
}
int call_grown_mapped(std::map<int, Growing> const &z, int b) { return grown_mapped(z, b); }

struct Parts {
    Growing parts[2];
};
int grown_array(Parts const &d, int n) {
    Parts const x = d;
    x.parts[0].n += n;
    int s = 0;
    for (int v : x.parts[0]) {
        s += v;
    }
    return s;
}
int call_grown_array(Parts const &z, int b) { return grown_array(z, b); }

// only the number of rows is that of z
int grown_elements(std::vector<Growing> const &d, int n) {
    std::vector<Growing> const x = d;
    x[0].n += n;
    int s = 0;
    for (auto const &row : x) {
        for (int v : row) {
            s += v;
        }
    }
    return s;
}
int call_grown_elements(std::vector<Growing> const &z, int b) { return grown_elements(z, b); }

int grown_in_loop(std::vector<Growing> const &r, int n) {
    int s = 0;
    for (Growing const &w : r) {
        Growing const x = w;
        x.n += n;
        for (int v : same(x, w.n)) {
            s += v;
        }
    }
    return s;
}

struct Deep {
    int const *p;
    std::unique_ptr<int> n;
    Deep(Deep const &other) : p(other.p), n(new int(*other.n)) {}
    int const *begin() const { return p; }
    int const *end() const { return p + *n; }
};
int deep(Deep const &d, int n) {
    Deep const x = d;
    *x.n += n;
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_deep(Deep const &z, int b) { return deep(z, b); }

struct Reader {
    int const *first;
    int const *at;
    int const *last;
    Reader(Reader const &other) : first(other.first), at(other.first), last(other.last) {}
    int const *begin() const { return at; }
    int const *end() const { return last; }
};
int rewind(Reader const &d) {
    Reader const x = d;
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_rewind(Reader const &z) { return rewind(z); }

struct Padded {
    int n;
    int extra;
    Padded(Padded const &other) : n(other.n + other.extra), extra(other.extra) {}
};
struct Box {
    Padded inner;
};
int padded(Box const &d) {
    Box const x = d;
    int s = 0;
    for (int i = 0; i < x.inner.n; ++i) {
        ++s;
    }
    return s;
}
int call_padded(Box const &z) { return padded(z); }

struct Mover {
    int const *first;
    int const *at;
    int const *last;
    Mover(Mover const &) = default;
    Mover(Mover &&other) : first(other.first), at(other.first), last(other.last) {}
    int const *begin() const { return at; }
    int const *end() const { return last; }
};
int moved(Mover &d) {
    Mover const x = static_cast<Mover &&>(d);
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_moved(Mover &z) { return moved(z); }

struct Piece {
    int const *p;
    int n;
    Piece(Piece const &) = default;
    template <class T>
        requires(!std::is_const_v<T> && !std::is_reference_v<T>)
    Piece(T &&other) : p(other.p), n(other.n * other.n) {}
    int const *begin() const { return p; }
    int const *end() const { return p + n; }
};
struct Whole {
    Piece in;
};
int taken(Whole &d) {
    Whole const x = static_cast<Whole &&>(d);
    int s = 0;
    for (int v : x.in) {
        s += v;
    }
    return s;
}
int call_taken(Whole &z) { return taken(z); }

struct Shape {
    int const *p;
    int n;
    Shape(int const *first, int length) : p(first), n(length) {}
    Shape(Shape const &) = default;
    virtual ~Shape() = default;
    virtual int size() const { return n; }
    int const *begin() const { return p; }
    int const *end() const { return p + size(); }
};
struct Single : Shape {
    using Shape::Shape;
    int size() const override { return 1; }
};
int shape(Shape const &d) {
    Shape const x = d;
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_shape(Shape const &z) { return shape(z); }
int shapes_in_loop(std::vector<Shape> const &r, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        Shape const x = r[i];
        for (int v : same(x, i)) {
            s += v;
        }
    }
    return s;
}

struct Part {
    int const *p;
    int n;
    int const *begin() const { return p; }
    int const *end() const { return p + n; }
};
int captured(Part &d, int n) {
    Part &x = d;
    auto sum = [=]() mutable {
        x.n += n;
        int s = 0;
        for (int v : x) {
            s += v;
        }
        return s;
    };
    return sum();
}
int call_captured(Part &z, int b) { return captured(z, b); }

int first(int n) {
    static int const m = n;
    int s = 0;
    for (int k = 0; k < m; ++k) {
        ++s;
    }
    return s;
}
int call_first(int big, int small) {
    int s = 0;
    for (int k = 0; k < big; ++k) {
        ++s;
    }
    s += first(big);
    for (int i = 0; i < small; ++i) {
        s += first(small);
    }
    return s;
}

int local_class(int n) {
    static int m = 5;
    struct Local {
        static void grow(int by) { m += by; }
    };
    Local::grow(n);
    int s = 0;
    for (int k = 0; k < m; ++k) {
        ++s;
    }
    return s;
}
int call_local_class(int b) { return local_class(b); }

int local_class_reference(int n) {
    static int &&m = 5;
    struct Local {
        static void grow(int by) { m += by; }
    };
    Local::grow(n);
    int s = 0;
    for (int k = 0; k < m; ++k) {
        ++s;
    }
    return s;
}
int call_local_class_reference(int b) { return local_class_reference(b); }

int first_row(Rows const &r, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        static Row const &x = r[i];
        for (int v : same(x, i)) {
            s += v;
        }
    }
    return s;
}

struct All {
    Row all;
    auto begin() const { return all.begin(); }
    auto end() const { return all.end(); }
};
struct Own : All {
    Row own;
    auto begin() const { return own.begin(); }
    auto end() const { return own.end(); }
};

int base(Own const &d) {
    All const &x = d;
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_base(Own const &z) { return base(z); }

int base_pointer(Own const *d) {
    All const *const x = d;
    int s = 0;
    for (int v : *x) {
        s += v;
    }
    return s;
}
int call_base_pointer(Own const *z) { return base_pointer(z); }

struct Two {
    Row a;
    Row b;
    operator Row const &() const { return b; }
    auto begin() const { return a.begin(); }
    auto end() const { return a.end(); }
};
int other_row(Two const &d) {
    Row const &x = d;
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_other_row(Two const &z) { return other_row(z); }

void grow(int const &m, int by) { const_cast<int &>(m) += by; }
int cast_away(int n, int by) {
    int m = n;
    grow(m, by);
    int s = 0;
    for (int i = 0; i < m; ++i) {
        ++s;
    }
    return s;
}
int call_cast_away(int a, int b) { return cast_away(a, b); }

void grow(int const *m, int by) { *const_cast<int *>(m) += by; }
int cast_away_pointer(int n, int by) {
    int m = n;
    grow(&m, by);
    int s = 0;
    for (int i = 0; i < m; ++i) {
        ++s;
    }
    return s;
}
int call_cast_away_pointer(int big) { return cast_away_pointer(1, big); }

int cast(All const &d) {
    auto const &x = static_cast<Own const &>(d);
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_cast(All const &z) { return cast(z); }

int sliced(Own const &d) {
    All const x = d;
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_sliced(Own const &z) { return sliced(z); }

int base_in_loop(std::vector<Own> const &d, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        All const &x = d[i];
        for (int v : same(x, i)) {
            s += v;
        }
    }
    return s;
}

struct Squares {
    int const *p;
    std::size_t n;
    Squares(Row const &v) : p(v.data()), n(v.size() * v.size()) {}
    int const *begin() const { return p; }
    int const *end() const { return p + n; }
};

int converted_in_loop(Rows const &r, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        Squares const x = r[i];
        for (int v : same(x, i)) {
            s += v;
        }
    }
    return s;
}

int constant(int n) {
    int const m = n;
    int s = 0;
    for (int k = 0; k < m; ++k) {
        ++s;
    }
    return s;
}
int call_constant(int a) { return constant(a); }

int unchanged(int n) {
    int m = n;
    int s = 0;
    for (int k = 0; k < m; ++k) {
        ++s;
    }
    return s;
}
int call_unchanged(int a) { return unchanged(a); }

int temporary(int n) {
    long const &m = n;
    int s = 0;
    for (int k = 0; k < m; ++k) {
        ++s;
    }
    return s;
}
int call_temporary(int a) { return temporary(a); }

int row(Row const &v) {
    auto const &x = v;
    int s = 0;
    for (int a : x) {
        s += a;
    }
    return s;
}
int call_row(Row const &z) { return row(z); }

int copy(Row const &v) {
    Row const x = v;
    int s = 0;
    for (int a : x) {
        s += a;
    }
    return s;
}
int call_copy(Row const &z) { return copy(z); }

int resource_copy(std::pmr::vector<int> const &v) {
    auto const x = v;
    int s = 0;
    for (int a : x) {
        s += a;
    }
    return s;
}
int call_resource_copy(std::pmr::vector<int> const &z) { return resource_copy(z); }

int numbers(std::vector<std::complex<double>> const &v) {
    auto const x = v;
    int s = 0;
    for (auto const &a : x) {
        s += a.real() > 0;
    }
    return s;
}
int call_numbers(std::vector<std::complex<double>> const &z) { return numbers(z); }

// what a function keeps can change in a copy, but not how many functions there are
int functions(std::vector<std::function<void()>> const &v) {
    auto const x = v;
    int s = 0;
    for ([[maybe_unused]] auto const &a : x) {
        ++s;
    }
    return s;
}
int call_functions(std::vector<std::function<void()>> const &z) { return functions(z); }

struct Counted {
    int const *p;
    int n;
    Counted(Counted const &other) : p(other.p), n(other.n) {}
};
int own_copy(Counted const &d) {
    Counted const x = d;
    int s = 0;
    for (int i = 0; i < x.n; ++i) {
        s += x.p[i];
    }
    return s;
}
int call_own_copy(Counted const &z) { return own_copy(z); }

int view(std::ranges::subrange<int const *> const &v) {
    auto const x = v;
    int s = 0;
    for (int a : x) {
        s += a;
    }
    return s;
}
int call_view(std::ranges::subrange<int const *> const &z) { return view(z); }

int nested_copy(Rows const &v) {
    Rows const x = v;
    int s = 0;
    for (Row const &a : x) {
        for (int b : a) {
            s += b;
        }
    }
    return s;
}
int call_nested_copy(Rows const &z) { return nested_copy(z); }

int nested_sets(std::vector<std::set<int>> const &v) {
    std::vector<std::set<int>> const x = v;
    int s = 0;
    for (auto const &a : x) {
        for (int b : a) {
            s += b;
        }
    }
    return s;
}
int call_nested_sets(std::vector<std::set<int>> const &z) { return nested_sets(z); }

int sets_in_loop(std::vector<std::set<int>> const &r, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        std::set<int> const x = r[i];
        for (int v : same(x, i)) {
            s += v;
        }
    }
    return s;
}

// containers next to what is counted, which the library builds from parts of its own
struct Table {
    Row values;
    std::map<int, int> sorted;
    std::unordered_map<int, int> index;
};
int table(Table const &d) {
    Table const x = d;
    int s = 0;
    for (int v : x.values) {
        s += v;
    }
    return s;
}
int call_table(Table const &z) { return table(z); }

// a copy of a pointer leads to the same object, whatever is mutable in that
int pointer(std::shared_ptr<Growing const> const &d) {
    std::shared_ptr<Growing const> const x = d;
    int s = 0;
    for (int v : *x) {
        s += v;
    }
    return s;
}
int call_pointer(std::shared_ptr<Growing const> const &z) { return pointer(z); }

int same_object(Growing const &d) {
    Growing const &x = d;
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_same_object(Growing const &z) { return same_object(z); }

int fixed(int n) {
    static int const m = 5;
    int s = n;
    for (int k = 0; k < m; ++k) {
        ++s;
    }
    return s;
}
int call_fixed(int small) {
    int s = 0;
    for (int i = 0; i < small; ++i) {
        s += fixed(i);
    }
    return s;
}

Row const shared(1000);
int keeps_shared() {
    static Row const &x = shared;
    int s = 0;
    for (int v : x) {
        s += v;
    }
    return s;
}
int call_shared() { return keeps_shared(); }

int read_by_lambda(int n) {
    int const &m = n;
    auto count = [m] {
        int s = 0;
        for (int k = 0; k < m; ++k) {
            ++s;
        }
        return s;
    };
    return count();
}
int call_read_by_lambda(int a) { return read_by_lambda(a); }

int by_pointer(Row const &v) {
    Row const *x = &v;
    int s = 0;
    for (int a : *x) {
        s += a;
    }
    return s;
}
int call_with_rows(Rows const &r, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        s += by_pointer(r[i]);
    }
    return s;
}

int row_in_loop(Rows const &r, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        auto const &x = r[i];
        for (int v : same(x, i)) {
            s += v;
        }
    }
    return s;
}

// making the copy takes a step for each element, and is a product: it is not proven to be a part
int copy_in_loop(Rows const &r, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        Row const x = r[i];
        for (int v : same(x, i)) {
            s += v;
        }
    }
    return s;
}

int number_in_loop(Row const &p, int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        long const &e = p[i];
        for (int k = 0; k < pick(e, i); ++k) {
            ++s;
        }
    }
    return s;
}
} // namespace ex
