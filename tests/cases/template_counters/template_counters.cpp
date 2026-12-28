// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// In a template, a call that depends on a template parameter does not show whether it can change the counter of a loop.
// It keeps its n iterations only if all functions that can be called get the counter by value or by reference to const.
// All results are incomplete, like everything that depends on template parameters.
//
// `restart` sets the counter back to zero for `budget` times, so that there are about n + budget iterations. How often
// the others do that depends on what they are given, and can be without end. So n is too low for all of these: through
// a member function, a function of the same class, a free function, one of the library, and one that only has a
// constant that depends on `T`.
//
// CHECK: ex::by_member O(iter@N) incomplete
// CHECK: ex::by_pointer O(iter@N) incomplete
// CHECK: ex::Sink::by_own_member O(iter@N) incomplete
// CHECK: ex::by_free_function O(iter@N) incomplete
// CHECK: ex::by_library O(iter@N) incomplete
// CHECK: ex::by_known_function O(iter@N) incomplete
//
// `take` gets a value in general, but a reference for some arguments of the template. With three arguments, the
// overload of `add` that takes a reference is called. `store<int &>` gets a reference, although it says `U`. So does
// `put` of a `Box<int &, T>`. `U &&` is a reference to any argument, and `any` takes one for each of its arguments.
// What `rest...` stands for can be two arguments.
//
// CHECK: ex::by_specialization O(iter@N) incomplete
// CHECK: ex::by_overload O(iter@N) incomplete
// CHECK: ex::by_partial_specialization O(iter@N) incomplete
// CHECK: ex::by_explicit_reference O(iter@N) incomplete
// CHECK: ex::by_explicit_member O(iter@N) incomplete
// CHECK: ex::by_class_argument O(iter@N) incomplete
// CHECK: ex::by_forwarding O(iter@N) incomplete
// CHECK: ex::by_pack O(iter@N) incomplete
// CHECK: ex::by_expansion O(iter@N) incomplete
//
// None of the functions called `adjust` that are visible takes three arguments. One that does is found when the type of
// `value` is known, and that can take a reference.
//
// CHECK: ex::by_no_overload O(iter@N*unknown(adjust)) incomplete
//
// The counter is an object itself here, and `back` goes one step back.
//
// CHECK: ex::by_changing_member O(iter@N) incomplete
//
// `in` can be a stream, which reads a number into the counter, or another class that does so and has a `-`. The `|` for
// a `Source` sets it back to zero.
//
// CHECK: ex::by_input O(iter@N) incomplete
// CHECK: ex::by_assigned_input O(iter@N) incomplete
// CHECK: ex::by_negated_input O(iter@N) incomplete
// CHECK: ex::by_free_operator O(iter@N) incomplete
//
// An object that is made from the counter can keep a reference to it.
//
// CHECK: ex::by_initialization O(iter@N) incomplete
// CHECK: ex::by_conversion O(iter@N) incomplete
// CHECK: ex::by_deduced_class O(iter@N) incomplete
// CHECK: ex::by_pair O(iter@N) incomplete
//
// Other names for the counter: `decltype(auto)`, because of the parentheses, a type that a trait makes, a cast, what
// a comma gives, and a pointer.
//
// CHECK: ex::by_other_name O(iter@N) incomplete
// CHECK: ex::by_trait O(iter@N) incomplete
// CHECK: ex::by_cast O(iter@N) incomplete
// CHECK: ex::by_comma O(iter@N) incomplete
// CHECK: ex::by_address O(iter@N) incomplete
//
// Without a call: a step back for `budget` times, and an assignment to one of two variables. That sets the counter to
// zero in every iteration if `first` is true, so that the loop does not end.
//
// CHECK: ex::by_step_back O(iter@N) incomplete
// CHECK: ex::by_choice O(iter@N) incomplete
//
// A function ends with a `return`, but not if there is an exception that is caught in the loop: `fail` sets the counter
// back and throws, for `budget` times. A `return` in a lambda only ends that, and there can be a whole loop in a
// statement expression, after `keep` has got a reference to the counter.
//
// CHECK: ex::by_caught_return O(iter@N) incomplete
// CHECK: ex::by_lambda O(iter@N*unknown([...] {...})) incomplete
// CHECK: ex::by_statement_expression O(iter@N) incomplete
//
// Another part of the `return` can go on with the loop, here for `budget` times. The function that gets a pointer to
// the counter can set it back before that.
//
// CHECK: ex::by_continue O(iter@N*unknown(ex::by_continue::reset)) incomplete
//
// `append` adds an element in each iteration, so that the second condition never ends the loop: there are n iterations.
// It is not looked at in the loop what `read` does with `i`, but the size of `values` is not a bound instead.
//
// CHECK: ex::by_second_counter O(iter@N) incomplete
// CHECK: ex::by_second_start O(iter@N) incomplete
// CHECK: ex::by_second_kept O(iter@N) incomplete
//
// The same for a generic lambda in a function that is not a template. The `break` is a condition as well.
//
// CHECK: ex::by_generic_lambda O(iter@N) incomplete
// CHECK: ex::by_generic_lambda_before O(iter@N) incomplete
// CHECK: ex::by_generic_lambda_call O(iter@N) incomplete
// CHECK: ex::by_generic_lambda_and_break O(iter@N) incomplete
//
// Control: the second condition is all there is to go on if the first one has no counter.
//
// CHECK: ex::by_only_counter O(m) incomplete
//
// `go` puts the iterator at another row, and `back` puts it back: that can be the largest row in each iteration. So the
// rows do not add up to a total, but there is a row in each iteration. The same for an index.
//
// CHECK: ex::by_row O(count(*it)*iter@N) incomplete
// CHECK: ex::by_row_in_generic_lambda O(count(*it)*iter@N) incomplete
// CHECK: ex::by_row_of_index O(iter@N*ptr[...]) incomplete
//
// Control: `look` gets a reference to const, so that each row is visited once.
//
// CHECK: ex::by_row_only_read O(n + total(ptr[...])) incomplete
//
// `take` gets an object that refers to the counter, which is not noticed: it is taken for a value.
//
// XFAIL: ex::by_wrapper O(iter@N) incomplete
//
// The result does not say which operator is called, only that it can do anything.
//
// XFAIL: ex::by_operator O(iter@N) incomplete
//
// `read` takes a reference and only reads it, so that there are n iterations. What a function does with a reference is
// not looked up in a template, as that takes too long if there are many overloads.
//
// XFAIL: ex::by_reader O(n) incomplete
//
// An argument for `...` is a copy of the counter, so that there are n iterations here too, but that is not recognized.
//
// XFAIL: ex::by_variadic O(n*unknown(print)) incomplete
//
// Controls: these cannot change the counter, so that there are n iterations. It is passed by value, by reference to
// const, to the overload with two arguments that takes a value, to a member function that is const, and to a container,
// which does not say what it costs to add an element.
//
// CHECK: ex::by_value O(n) incomplete
// CHECK: ex::by_dependent_value O(n) incomplete
// CHECK: ex::by_constant_reference O(n) incomplete
// CHECK: ex::by_other_overload O(n) incomplete
// CHECK: ex::by_free_value O(n) incomplete
// CHECK: ex::by_constant_member O(n) incomplete
// CHECK: ex::by_container O(n*unknown(push_back)) incomplete
//
// Controls: as an index, in a sum, a comparison and a conversion, and in the last thing that the function does.
//
// CHECK: ex::by_reading O(n) incomplete
// CHECK: ex::by_return O(n) incomplete
//
// Controls: a `>>` that something is calculated with is not that of a stream, `->` reads an iterator, and the `+` for
// strings is visible, but does not change a number.
//
// CHECK: ex::by_shift O(n) incomplete
// CHECK: ex::by_arrow O(count(items)) incomplete
// CHECK: ex::by_sum O(n) incomplete
//
// Of `call` and `run` nothing is known. The result says so, and that is also true for what they do to the counter: the
// n iterations are those of the loop as it is written.
//
// CHECK: ex::by_unknown_callable O(n*unknown(ex::by_unknown_callable::call)) incomplete
// CHECK: ex::by_unknown_member O(n*unknown(run)) incomplete

#include <functional>
#include <map>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace ex {
template <typename T> struct Sink {
    int last = 0;
    int *kept = nullptr;
    void restart(int &i, int &budget) {
        if (budget > 0) {
            --budget;
            i = 0;
        }
    }
    void fail(int &i, int &budget) {
        if (budget > 0) {
            --budget;
            i = 0;
            throw budget;
        }
    }
    void by_own_member(T const &, int n, int budget) {
        for (int i = 0; i < n; ++i) {
            this->restart(i, budget);
        }
    }
    void add(int i, T const &) { last = i; }
    void add(int &i, T const &, int) { i = last; }
    void value(int i) { last = i; }
    void dependent_value(T value) { last = value; }
    void constant(int const &i) { last = i; }
    void read(int &i) { last = i; }
    void keep(int &i, T const &) { kept = &i; }
    void restart_kept() { *kept = 0; }
    void operator<<(int &i) { i = last; }
};
template <typename T> void by_member(Sink<T> &sink, int n, int budget) {
    for (int i = 0; i < n; ++i) {
        sink.restart(i, budget);
    }
}
template <typename T> void by_pointer(Sink<T> *sink, int n, int budget) {
    for (int i = 0; i < n; ++i) {
        sink->restart(i, budget);
    }
}

template <typename T> void set_back(T const &, int &i) { i = 0; }
template <typename T> void by_free_function(T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        set_back(value, i);
    }
}
template <typename T> void by_library(T value, int n) {
    for (int i = 0; i < n; ++i) {
        value = std::exchange(i, value);
    }
}
void divide(int &i, unsigned long by) { i = i / static_cast<int>(by); }
template <typename T> void by_known_function(int n) {
    for (int i = 0; i < n; ++i) {
        divide(i, sizeof(T));
    }
}

template <typename T> struct Special {
    void take(int) {}
};
template <> struct Special<int> {
    void take(int &i) { i = 0; }
};
template <typename T> void by_specialization(Special<T> &special, int n) {
    for (int i = 0; i < n; ++i) {
        special.take(i);
    }
}
template <typename T> void by_overload(Sink<T> &sink, T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        sink.add(i, value, 1);
    }
}
template <typename U, typename T> void store(U target, T const &) { target = 0; }
template <typename T> void by_explicit_reference(T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        store<int &>(i, value);
    }
}
template <typename T> struct Setter {
    template <typename U> void set(U target) { target = 0; }
};
template <typename T> void by_explicit_member(Setter<T> &setter, int n) {
    for (int i = 0; i < n; ++i) {
        setter.template set<int &>(i);
    }
}
template <typename U, typename T> struct Box {
    void put(U target, T const &) { target = 0; }
};
template <typename T> void by_class_argument(Box<int &, T> &box, T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        box.put(i, value);
    }
}
template <typename T> struct ForPointers {
    void take(int) {}
};
template <typename T> struct ForPointers<T *> {
    void take(int &i) { i = 0; }
};
template <typename T> void by_partial_specialization(ForPointers<T> &object, int n) {
    for (int i = 0; i < n; ++i) {
        object.take(i);
    }
}
template <typename T, typename U> void forward(T const &, U &&target) { target = 0; }
template <typename T> void by_forwarding(T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        forward(value, i);
    }
}
template <typename T> struct Many {
    template <typename... U> void any(U &...targets) { ((targets = 0), ...); }
    void any(int, T const &) {}
    void some(int, int) {}
    void some(int &i, int, int) { i = 0; }
};
template <typename T> void by_pack(Many<T> &many, T &value, int n) {
    for (int i = 0; i < n; ++i) {
        many.any(i, value);
    }
}
template <typename T, typename... Rest> void by_expansion(Many<T> &many, int n, Rest... rest) {
    for (int i = 0; i < n; ++i) {
        many.some(i, rest...);
    }
}
void adjust(int) {}
template <typename T> void by_no_overload(T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        adjust(i, value, n);
    }
}

template <typename T> struct Position {
    int at = 0;
    void back() { --at; }
    void look() const {}
    Position &operator++() {
        ++at;
        return *this;
    }
    bool operator<(Position const &other) const { return at < other.at; }
};
template <typename T> void by_changing_member(Position<T> end, int budget) {
    for (Position<T> i{}; i < end; ++i) {
        if (budget > 0) {
            --budget;
            i.back();
        }
    }
}
template <typename T> void by_constant_member(Position<T> n) {
    for (Position<T> i{}; i < n; ++i) {
        i.look();
    }
}

template <typename T> void by_input(T &in, int n) {
    for (int i = 0; i < n; ++i) {
        in >> i;
    }
}
template <typename T> void by_assigned_input(T in, int n) {
    for (int i = 0; i < n; ++i) {
        in = in >> i;
    }
}
template <typename T> void by_negated_input(T &in, int n) {
    for (int i = 0; i < n; ++i) {
        -(in >> i);
    }
}
template <typename T> struct Source {};
template <typename T> void operator|(Source<T> &, int &i) { i = 0; }
template <typename T> void by_free_operator(Source<T> &source, int n) {
    for (int i = 0; i < n; ++i) {
        source | i;
    }
}

template <typename T> struct Holder {
    int &held;
    Holder(int &i) : held(i) {}
};
template <typename T> void by_initialization(int n) {
    for (int i = 0; i < n; ++i) {
        Holder<T> holder = i;
        holder.held = 0;
    }
}
template <typename T> void by_conversion(int n) {
    for (int i = 0; i < n; ++i) {
        Holder<T>(i).held = 0;
    }
}
template <typename T> struct Keeper {
    int &kept;
    Keeper(int &i, T const &) : kept(i) {}
};
template <typename T> void by_deduced_class(T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        Keeper(i, value).kept = 0;
    }
}
template <typename T> void by_pair(T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        std::pair<int &, T> pair(i, value);
        pair.first = 0;
    }
}
template <typename T> void by_other_name(int n) {
    for (T i = 0; i < n; ++i) {
        decltype(auto) other = (i);
        other = 0;
    }
}
template <typename T> void by_trait(int n) {
    for (int i = 0; i < n; ++i) {
        typename std::add_lvalue_reference<T>::type other = i;
        other = 0;
    }
}
template <typename T> void by_cast(int n) {
    for (T i = 0; i < n; ++i) {
        static_cast<T &>(i) = 0;
    }
}
template <typename T> void by_comma(T value, int n) {
    for (T i = 0; i < n; ++i) {
        (value, i) = 0;
    }
}
template <typename T> void by_address(int n) {
    for (T i = 0; i < n; ++i) {
        T *other = &i;
        *other = 0;
    }
}
template <typename T> void by_step_back(T n, int budget) {
    for (T i = 0; i < n; ++i) {
        if (budget > 0) {
            --budget;
            --i;
        }
    }
}
template <typename T> void by_choice(T other, int n, bool first) {
    for (int i = 0; i < n; ++i) {
        (first ? i : other) = 0;
    }
}
template <typename T> void by_caught_return(Sink<T> &sink, int n, int budget) {
    for (int i = 0; i < n; ++i) {
        try {
            return sink.fail(i, budget);
        } catch (...) {
        }
    }
}
template <typename T> void by_lambda(Sink<T> &sink, int n, int budget) {
    for (int i = 0; i < n; ++i) {
        [&] { return sink.restart(i, budget); }();
    }
}
template <typename T> int by_statement_expression(Sink<T> &sink, T const &value, int n, int budget) {
    return ({
        int i = 0;
        sink.keep(i, value);
        for (; i < n; ++i) {
            if (budget-- > 0) {
                sink.restart_kept();
            }
        }
        0;
    });
}
template <typename T> int by_continue(int (*reset)(T *), int n, int budget) {
    for (T i = 0; i < n; ++i) {
        if (i == n - 1) {
            return reset(&i), ({
                       if (budget-- > 0) {
                           continue;
                       }
                       0;
                   });
        }
    }
    return 0;
}
void append(std::vector<int> &values) { values.push_back(0); }
template <typename T> void by_second_counter(Sink<T> &sink, std::vector<int> &values, int n) {
    for (int i = 0, j = 0; i < n && j < values.size(); ++i, ++j) {
        sink.read(i);
        append(values);
    }
}
template <typename T> void by_second_start(int a, int b, std::vector<int> &values, int n) {
    int j = 0;
    for (T i{a, b}; i < n && j < values.size(); ++i, ++j) {
        append(values);
    }
}
template <typename T> void by_second_kept(Sink<T> &sink, T const &value, std::vector<int> &values, int n) {
    int i = 0;
    sink.keep(i, value);
    for (int j = 0; i < n && j < values.size(); ++i, ++j) {
        append(values);
    }
}
struct Reader {
    int last = 0;
    void read(int &i) { last = i; }
};
template <typename Any> void read_with(Any &any, int &i) { any.read(i); }
void by_generic_lambda(Reader &reader, std::vector<int> &values, int n) {
    for (int i = 0, j = 0; i < n && j < values.size(); ++i, ++j) {
        [&](auto &any) { read_with(any, i); }(reader);
        append(values);
    }
}
void by_generic_lambda_call(Reader &reader, std::vector<int> &values, int n) {
    for (int i = 0, j = 0; i < n && j < values.size(); ++i, ++j) {
        [&](auto &any) { any.read(i); }(reader);
        append(values);
    }
}
void by_generic_lambda_before(Reader &reader, std::vector<int> &values, int n) {
    int i = 0;
    [&](auto &any) { read_with(any, i); }(reader);
    for (int j = 0; i < n && j < values.size(); ++i, ++j) {
        append(values);
    }
}
void raise(int &m) { ++m; }
void by_generic_lambda_and_break(Reader &reader, int m, int n) {
    for (int i = 0, j = 0; i < n; ++i, ++j) {
        if (j >= m) {
            break;
        }
        [&](auto &any) { read_with(any, i); }(reader);
        raise(m);
    }
}
template <typename T> void by_only_counter(T const &more, int m) {
    for (int j = 0; more < 5 && j < m; ++j) {
    }
}
using Rows = std::vector<std::vector<int>>;
template <typename T> struct Cursor {
    Rows::iterator kept, largest;
    void go(Rows::iterator &it, T const &) {
        kept = it;
        it = largest;
    }
    void back(Rows::iterator &it, T const &) { it = kept; }
    void look(int const &, T const &) {}
    void go_to(int &i, T const &) { i = 0; }
    void take(std::reference_wrapper<int> i, T const &) { i.get() = 0; }
};
template <typename T> void by_row(Cursor<T> &cursor, T const &value, Rows &rows, int &sum) {
    for (auto it = rows.begin(); it != rows.end(); ++it) {
        cursor.go(it, value);
        for (int x : *it) {
            sum += x;
        }
        cursor.back(it, value);
    }
}
template <typename C> void go_with(C &cursor, Rows::iterator &it) { cursor.go(it, 0); }
template <typename C> void back_with(C &cursor, Rows::iterator &it) { cursor.back(it, 0); }
void by_row_in_generic_lambda(Cursor<int> &cursor, Rows &rows, int &sum) {
    for (auto it = rows.begin(); it != rows.end(); ++it) {
        [&](auto &any) { go_with(any, it); }(cursor);
        for (int x : *it) {
            sum += x;
        }
        [&](auto &any) { back_with(any, it); }(cursor);
    }
}
template <typename T> void by_row_of_index(Cursor<T> &cursor, T const &value, int const *ptr, int n, int &sum) {
    for (int i = 0; i < n; ++i) {
        cursor.go_to(i, value);
        for (int k = ptr[i]; k < ptr[i + 1]; ++k) {
            sum += k;
        }
    }
}
template <typename T> void by_row_only_read(Cursor<T> &cursor, T const &value, int const *ptr, int n, int &sum) {
    for (int i = 0; i < n; ++i) {
        cursor.look(i, value);
        for (int k = ptr[i]; k < ptr[i + 1]; ++k) {
            sum += k;
        }
    }
}
template <typename T> void by_wrapper(Cursor<T> &cursor, T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        cursor.take(i, value);
    }
}
template <typename T> void by_operator(Sink<T> &sink, int n) {
    for (int i = 0; i < n; ++i) {
        sink << i;
    }
}

template <typename T> void by_value(Sink<T> &sink, int n) {
    for (int i = 0; i < n; ++i) {
        sink.value(i);
    }
}
template <typename T> void by_dependent_value(Sink<T> &sink, int n) {
    for (int i = 0; i < n; ++i) {
        sink.dependent_value(i);
    }
}
template <typename T> void by_constant_reference(Sink<T> &sink, int n) {
    for (int i = 0; i < n; ++i) {
        sink.constant(i);
    }
}
template <typename T> void by_reader(Sink<T> &sink, int n) {
    for (int i = 0; i < n; ++i) {
        sink.read(i);
    }
}
template <typename T> void print(T const &, ...);
template <typename T> void by_variadic(T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        print(value, i);
    }
}
template <typename T> void by_other_overload(Sink<T> &sink, T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        sink.add(i, value);
    }
}
template <typename T> void by_free_value(T const &value, int n) {
    for (int i = 0; i < n; ++i) {
        store(i, value);
    }
}
template <typename T> void by_container(std::vector<T> &values, int n) {
    for (int i = 0; i < n; ++i) {
        values.push_back(i);
    }
}
template <typename T> T by_reading(T const *values, T factor, int n) {
    T sum = 0;
    for (int i = 0; i < n; ++i) {
        if (factor < i) {
            sum += values[i] * i + static_cast<T>(i) - T(i);
        }
    }
    return sum;
}
template <typename T> int by_shift(T bits, int n) {
    int count = 0;
    for (int i = 0; i < n; ++i) {
        if ((bits >> i) & 1) {
            ++count;
        }
    }
    return count;
}
template <typename K, typename V> V by_arrow(std::map<K, V> const &items) {
    V sum = 0;
    for (auto it = items.begin(); it != items.end(); ++it) {
        sum += it->second;
    }
    return sum;
}
template <typename T> T by_sum(T const *values, T offset, int n) {
    using std::operator+;
    T sum = 0;
    for (int i = 0; i < n; ++i) {
        sum += values[i + offset];
    }
    return sum;
}
template <typename T> void by_return(Sink<T> &sink, int n, int last) {
    for (int i = 0; i < n; ++i) {
        if (i == last) {
            return sink.restart(i, last);
        }
    }
}
template <typename Call> void by_unknown_callable(Call call, int n) {
    for (int i = 0; i < n; ++i) {
        call(i);
    }
}
template <typename T> void by_unknown_member(T &object, int n) {
    for (int i = 0; i < n; ++i) {
        object.run(i);
    }
}
} // namespace ex
