// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The cost of a call is expressed in the caller's own terms: parameters are replaced by the arguments in every kind of
// size, a local variable of the callee by what it was computed from. What is left has no meaning in the caller, and
// carries the name of the callee, so that it is never mistaken for a variable of the caller with the same name.
//
// `n` in square() is k*k, where k is the caller's n
// CHECK: ex::square O(n)
// CHECK: ex::call_square O(n^2)
// CHECK: ex::call_square_constant O(1)
// a constant offset does not matter, and the number of rows of a grid is that of the caller's grid
// CHECK: ex::call_all_but_one O(m)
// CHECK: ex::call_local_reference O(count(model.rows))
// the variable changes, so its initial value says nothing about the size
// CHECK: ex::call_grown O(grown::n)
// a container that is local to the callee; not the caller's own `found`
// CHECK: ex::call_sort_local O(count(found) + count(sort_local::found)*log(count(sort_local::found)))
//
// members, elements, logarithms and default arguments
// CHECK: ex::call_members O(a.size + b.size)
// CHECK: ex::call_members_address O(a.size)
// CHECK: ex::call_sort O(count(w)*log(count(w)))
// CHECK: ex::call_default O(default_size)
// each argument of a parameter pack is an argument of its own
// CHECK: ex::call_pack O(count(a) + count(b))
// an overloaded operator does not hide the parameter below it
// CHECK: ex::call_dereferenced O(count(*box))
// functions of the same name in two classes are not the same function
// CHECK: ex::call_both_runs O(count(First::run::items) + count(Second::run::items)^2 + unknown(ex::load))
// the size of the callee's own object is not that of the caller's object
// CHECK: ex::Owner::call_own_size O(size(...))
//
// a closure: its captures belong to the function that made it, wherever it is called
// CHECK: ex::call_made O(count(w)*n)
// CHECK: ex::pass_made O(count(w)*n)

#include <algorithm>
#include <vector>

namespace ex {
void square(int k) {
    int n = k * k;
    for (int i = 0; i < n; ++i) {
    }
}
void call_square(int n) { square(n); }
void call_square_constant() { square(3); }

void all_but_one(int n) {
    for (int i = 0; i < n - 1; ++i) {
    }
}
void call_all_but_one(int m) { all_but_one(m); }

struct Grid {
    int size;
    std::vector<int> rows;
};
void local_reference(Grid const &grid) {
    auto const &rows = grid.rows;
    for (int row : rows) {
        (void)row;
    }
}
void call_local_reference(Grid const &model) { local_reference(model); }

void grown(int k) {
    int n = k;
    n *= n;
    for (int i = 0; i < n; ++i) {
    }
}
void call_grown(int n) { grown(n); }

void sort_local(int x) {
    std::vector<int> found;
    found.push_back(x);
    std::sort(found.begin(), found.end());
}
void call_sort_local(std::vector<int> const &found) {
    for (int x : found) {
        (void)x;
    }
    sort_local(1);
}

void members(Grid const &grid) {
    for (int i = 0; i < grid.size; ++i) {
    }
}
void call_members(Grid const &a, Grid const &b) {
    members(a);
    members(b);
}

void members_address(Grid const *grid) {
    for (int i = 0; i < grid->size; ++i) {
    }
}
void call_members_address(Grid const &a) { members_address(&a); }

void sort(std::vector<int> &values) { std::sort(values.begin(), values.end()); }
void call_sort(std::vector<int> &w) { sort(w); }

int default_size;
void with_default(int n = default_size) {
    for (int i = 0; i < n; ++i) {
    }
}
void call_default() { with_default(); }

long sum(std::vector<int> const &values) {
    long result = 0;
    for (int value : values) {
        result += value;
    }
    return result;
}
template <class... T> long sum_all(T const &...args) { return (sum(args) + ...); }
long call_pack(std::vector<int> const &a, std::vector<int> const &b) { return sum_all(a, b); }

struct Box {
    std::vector<int> values;
    std::vector<int> const &operator*() const { return values; }
};
void dereferenced(Box const &b) {
    for (int value : *b) {
        (void)value;
    }
}
void call_dereferenced(Box const &box) { dereferenced(box); }

struct Items {
    int n;
    int size() const { return n; }
    void visit() const {
        for (int i = 0; i < size(); ++i) {
        }
    }
};
struct Owner {
    Items items;
    void call_own_size() const { items.visit(); }
};

auto make(std::vector<int> &values) {
    return [&values](int times) {
        for (int i = 0; i < times; ++i) {
            for (int &value : values) {
                value = i;
            }
        }
    };
}
template <class Job> void run(Job job, int count) { job(count); }
void call_made(std::vector<int> &w, int n) { make(w)(n); }
void pass_made(std::vector<int> &w, int n) {
    auto job = make(w);
    run(job, n);
}

std::vector<int> load();
struct First {
    static int run() {
        auto items = load();
        int result = 0;
        for (int x : items) {
            result += x;
        }
        return result;
    }
};
struct Second {
    static int run() {
        auto items = load();
        int result = 0;
        for (int x : items) {
            for (int y : items) {
                result += x * y;
            }
        }
        return result;
    }
};
int call_both_runs() { return First::run() + Second::run(); }
} // namespace ex
