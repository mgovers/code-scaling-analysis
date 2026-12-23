// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// In a template, a call with a qualifier (`this->Sink<T>::add(v)`) does not show what passing the arguments costs. It
// is only resolved if that is proven to be nothing.
//
// The argument is converted by a constructor with a loop over it, which makes an object of another size, or it is
// copied. The functions of `Sink` themselves are constant, except for `show`: that has a loop over the n^2 cells of a
// `Grid` made of n numbers.
//
// CHECK: ex::Of::convert O(unknown(add))
// CHECK: ex::Of::convert_number O(unknown(repeat))
// CHECK: ex::Of::convert_to_larger O(unknown(show))
// CHECK: ex::Of::copy_vector O(unknown(keep))
// CHECK: ex::Of::copy_value O(unknown(store))
//
// The first parameter of `Pair` is the second one here, so that `T` is converted to a `U`. The other way around, they
// are the same.
//
// CHECK: ex::Flipped::call O(unknown(run))
// CHECK: ex::Straight::call O(n)
//
// A variable of the caller is changed through a reference: `restart` sets the counter back to 0 for `budget` times, and
// `square` makes the number larger before a loop up to it.
//
// CHECK: ex::Of::change_counter O(n*unknown(restart))
// CHECK: ex::Of::change_number O(n + unknown(square))
//
// Control: `look` is constant and cannot change the counter, so that the loop has n iterations.
//
// CHECK: ex::Of::read_counter O(n)
//
// Controls: a reference to an object of the same type, a number for another type of number, and pointers. Each function
// has one loop: over the numbers in v, or up to n.
//
// CHECK: ex::Of::same_type O(count(v))
// CHECK: ex::Of::same_value O(n)
// CHECK: ex::Of::other_number O(n)
// CHECK: ex::Of::pointer O(n)
//
// A smart pointer gives access to the members of what it points to. These are not `reset` of the pointer, which is
// constant, or a standard algorithm.
//
// CHECK: ex::reset_target O(unknown(reset))
// CHECK: ex::sort_target O(unknown(sort))

#include <memory>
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
struct Repeated {
    long value = 0;
    Repeated(int n) {
        for (int i = 0; i < n; ++i) {
            value += i;
        }
    }
};
struct Grid {
    std::vector<int> cells;
    Grid(std::vector<int> const &v) {
        for (int x : v) {
            for (int y : v) {
                cells.push_back(x * y);
            }
        }
    }
};

template <typename T> struct Sink {
    void add(Sum const &) {}
    void repeat(Repeated const &) {}
    void show(Grid const &grid) {
        for (int x : grid.cells) {
            last = x;
        }
    }
    void keep(std::vector<int>) {}
    void store(T) {}
    void view(std::vector<int> const &v) {
        for (int x : v) {
            last = x;
        }
    }
    void fill_with(T const &, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
    void count_to(long n) {
        for (long i = 0; i < n; ++i) {
        }
    }
    void read(T const *, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
    void restart(int &i, int &budget) {
        if (budget > 0) {
            --budget;
            i = 0;
        }
    }
    void square(int &n) { n = n * n; }
    void look(int const &i) { last = i; }
    int last = 0;
};
template <typename T> struct Of : Sink<T> {
    void convert(std::vector<int> const &v) { this->Sink<T>::add(v); }
    void convert_number(int n) { this->Sink<T>::repeat(n); }
    void convert_to_larger(std::vector<int> const &v) { this->Sink<T>::show(v); }
    void copy_vector(std::vector<int> const &v) { this->Sink<T>::keep(v); }
    void copy_value(T const &value) { this->Sink<T>::store(value); }
    void change_counter(int n, int budget) {
        for (int i = 0; i < n; ++i) {
            this->Sink<T>::restart(i, budget);
        }
    }
    void change_number(int n) {
        this->Sink<T>::square(n);
        for (int i = 0; i < n; ++i) {
        }
    }
    void read_counter(int n) {
        for (int i = 0; i < n; ++i) {
            this->Sink<T>::look(i);
        }
    }
    void same_type(std::vector<int> &v) { this->Sink<T>::view(v); }
    void same_value(T &value, int n) { this->Sink<T>::fill_with(value, n); }
    void other_number(int n) { this->Sink<T>::count_to(n); }
    void pointer(T *values, int n) { this->Sink<T>::read(values, n); }
};

template <typename T, typename U> struct Pair {
    void run(T const &, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
};
template <typename T, typename U> struct Flipped : Pair<U, T> {
    void call(T const &value, int n) { this->Pair<U, T>::run(value, n); }
};
template <typename T, typename U> struct Straight : Pair<T, U> {
    void call(T const &value, int n) { this->Pair<T, U>::run(value, n); }
};

template <typename T> void reset_target(std::unique_ptr<T> &pointer) { pointer->T::reset(); }
template <typename T> void sort_target(std::unique_ptr<T> &pointer, int n) { pointer->T::sort(n); }
} // namespace ex
