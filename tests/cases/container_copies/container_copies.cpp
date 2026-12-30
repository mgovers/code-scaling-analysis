// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Copying a container of the standard library takes one step for each of its elements, if copying one of those is
// constant. It costs the same as a loop over them: `v` has count(v) elements, and the rows of `rows` have total(rows)
// together. Only the function that makes a copy counts it. An argument that is passed by value is copied by the caller.
//
// CHECK: ex::constructs O(count(v)) complete
// CHECK: ex::assigns O(count(w)) complete
// CHECK: ex::passes O(count(v)) complete
// CHECK: ex::captures O(count(v)) complete
// CHECK: ex::Results::get O(count(values)) complete
// CHECK: ex::copies_text O(count(text)) complete
// CHECK: ex::copies_pairs O(count(v)) complete
// CHECK: ex::copies_arrays O(count(v)) complete
//
// n times, all of it: this looks linear if the copy is not counted
//
// CHECK: ex::copies_in_loop O(count(v)*n) complete
// CHECK: ex::pushes_in_loop O(count(row)*n) complete
// CHECK: ex::pushes_to_front O(count(row)*n) complete
//
// Each row in a loop, which is not counted: the loop can swap each row in turn with the same large one, and then the
// copies have more in them than all rows together.
//
// CHECK: ex::copies_rows O(count(rows)) incomplete
// CHECK: ex::takes_rows_by_value O(count(rows)) incomplete
// CHECK: ex::copies_tables O(count(tables)) incomplete
// CHECK: ex::copies_swapped_rows O(count(rows)) incomplete
// a gap: nothing is swapped here
//
// XFAIL: ex::copies_rows O(count(rows) + total(rows)) complete
//
// Another row than that of the loop has a size of its own, and is copied each time.
//
// CHECK: ex::copies_first_row O(count(rows)*count(rows[...])) complete
//
// An algorithm can copy the function that it is given, with all that is in it: `sort` does that for each part.
//
// CHECK: ex::sorts_by_captured O(count(keys) + count(v)*log(count(v))) incomplete
// CHECK: ex::sorts_by_moved O(count(v)*log(count(v))) incomplete
// CHECK: ex::sorts_by_reference O(count(v)*log(count(v))) complete
// not if it cannot be copied
// CHECK: ex::visits_with_pointer O(count(v)) complete
// CHECK: ex::visits_with_only_moved O(count(v)) complete
//
// all rows at once, which costs the same. Destroying the copy is not counted: it takes a step for each row.
//
// CHECK: ex::copies_nested O(count(rows) + total(rows)) incomplete
// CHECK: ex::copies_texts O(count(texts) + total(texts)) incomplete
//
// a constant cannot be moved from: this copies it
//
// CHECK: ex::moves_constant O(count(v)) complete
// CHECK: ex::casts_constant O(count(v)) complete
// CHECK: ex::pushes_constant O(count(row)) complete
//
// lists and trees go from element to element. Destroying the copy is not counted: it does that too.
//
// CHECK: ex::copies_list O(count(v)) incomplete
// CHECK: ex::copies_forward_list O(count(v)) incomplete
// CHECK: ex::copies_deque O(count(v)) incomplete
// CHECK: ex::copies_set O(count(v)) incomplete
// CHECK: ex::copies_multiset O(count(v)) incomplete
// CHECK: ex::copies_numbers O(count(m)) incomplete
// CHECK: ex::copies_multimap O(count(m)) incomplete
//
// The default value of a member or a parameter is written somewhere else: `input` in it is the member, which is `big`
// here, and not the parameter with that name. So the size of what is copied is not known.
//
// CHECK: ex::copies_member_default O(1) incomplete
// CHECK: ex::copies_argument_default O(unknown(ex::takes_defaults)) incomplete
// also if the function makes another copy itself, which is counted, and after a default value in a default value
// CHECK: ex::copies_and_member_default O(count(input)) incomplete
// CHECK: ex::copies_and_nested_default O(count(input)) incomplete
// the parameter of a copy constructor that the compiler writes has no name, so its size cannot be shown
// CHECK: ex::Copied::Copied O(1) incomplete
//
// A copy that a called function makes is listed, and not counted: what the size of an argument is in the call does not
// say what it is when the function copies it. `copies_swapped_text` passes three characters and copies `large`, and
// `copies_padded_text` copies n texts of n characters and more. It does not matter whether the argument has a name, how
// many functions are in between, or whether the function changes anything.
//
// CHECK: ex::copies_in_call O(1) incomplete
// CHECK: ex::copies_two_calls_down O(1) incomplete
// CHECK: ex::copies_moved_in_call O(1) incomplete
// CHECK: ex::gets_in_loop O(n) incomplete
// CHECK: ex::copies_in_default_call O(1) incomplete
// CHECK: ex::copies_default_reference O(1) incomplete
// CHECK: ex::copies_in_virtual_call O(1) incomplete
// CHECK: ex::copies_in_lambda O(1) incomplete
// CHECK: ex::copies_swapped_text O(1) incomplete
// CHECK: ex::copies_padded_text O(n) incomplete
// CHECK: ex::pushes_assigned_text O(1) incomplete
// CHECK: ex::copies_swapped_result O(1) incomplete
// CHECK: ex::copies_swapped_member O(1) incomplete
// CHECK: ex::copies_swapped_row_in_call O(count(rows)) incomplete
// the row is swapped back before the next element, but a loop that swaps what it goes through has no known size
// XFAIL: ex::copies_swapped_row_in_row O(count(rows) + total(rows)) incomplete
// the caller copies `v` and `small` to pass them, which is counted, and the function copies something again
// CHECK: ex::copies_value_in_call O(count(v)) incomplete
// CHECK: ex::copies_swapped_in_closure O(count(small)) incomplete
// in a recursion it is listed as well, as is the depth
// CHECK: ex::copies_in_recursion O(depth(copies_in_recursion)) incomplete
//
// the same in a template that is not instantiated, where Clang has not converted the arguments yet
// CHECK: ex::Template::copies_literal O(1) incomplete
// CHECK: ex::Template::copies_written_list O(1) incomplete
// CHECK: ex::Template::copies_named O(1) incomplete
//
// controls: calls of functions that do not copy
//
// CHECK: ex::reads_two_calls_down O(1) complete
// CHECK: ex::sums_in_call O(count(v)) complete
//
// controls: nothing is copied, or only something of a fixed size
//
// CHECK: ex::moves O(1) complete
// CHECK: ex::returns_local O(1) complete
// CHECK: ex::returns_parameter O(1) complete
// CHECK: ex::passes_temporary O(1) complete
// CHECK: ex::refers O(1) complete
// CHECK: ex::pushes_moved O(1) complete
// CHECK: ex::copies_array O(1) complete
// CHECK: ex::copies_view O(1) complete
//
// a compiler may construct the result in place, also if it is constant: it is not known whether it is copied
//
// CHECK: ex::returns_constant O(1) incomplete
//
// but not if it depends on `first` which of the two it is: then one of them is copied
//
// CHECK: ex::returns_one_of_two O(count(a) + count(b)) complete
//
// Not proven, so only listed: code of the user can run for each element or allocation, or there is more to do than to
// go through the elements. A table of hashes can be much larger than what is in it, assigning to a list or to rows
// destroys what was in it, inserting moves what is behind it, and to copy a tree some libraries compare the elements.
//
// CHECK: ex::copies_unknown O(1) incomplete
// CHECK: ex::copies_unknown_rows O(1) incomplete
// CHECK: ex::own_allocator O(1) incomplete
// CHECK: ex::own_resource O(1) incomplete
// CHECK: ex::specialized_allocator O(1) incomplete
// CHECK: ex::specialized_order O(1) incomplete
// CHECK: ex::specialized_pair O(1) incomplete
// CHECK: ex::partly_specialized_pair O(1) incomplete
// CHECK: ex::copies_words O(1) incomplete
// CHECK: ex::copies_hashes O(1) incomplete
// CHECK: ex::assigns_list O(1) incomplete
// CHECK: ex::assigns_rows O(1) incomplete
// CHECK: ex::inserts_range O(1) incomplete
// CHECK: ex::copies_end_of_text O(1) incomplete
// CHECK: ex::copies_table O(1) incomplete
// CHECK: ex::copies_specialized_vectors O(1) incomplete
// CHECK: ex::specialized_vector O(unknown(std::vector::vector)) incomplete
//
// an object that is converted to a container has another size than the container, and so can one of a derived class; a
// temporary has no name
//
// CHECK: ex::converts O(1) incomplete
// CHECK: ex::moves_converted O(unknown(ex::Derived::Derived)) incomplete
// CHECK: ex::casts_converted O(unknown(ex::Derived::Derived)) incomplete
// CHECK: ex::copies_base O(1) incomplete
// CHECK: ex::copies_temporary O(1) incomplete
//
// `emplace_back` can call any constructor. This one copies the text from the second character, although it is moved.
//
// CHECK: ex::emplaces_end_of_text O(1) incomplete
//
// known gaps, which are only listed too: a copy by `emplace_back`, a list in a vector (which moves the lists if it
// grows, and that is only recognized for elements that are destroyed in one step), elements of an own class, a class
// with a container in it, one of two containers, a container in a map, and a parameter by value of a function that an
// algorithm calls
//
// CHECK: ex::emplaces O(1) incomplete
// CHECK: ex::pushes_list O(1) incomplete
// CHECK: ex::copies_own O(1) incomplete
// CHECK: ex::copies_class O(1) incomplete
// CHECK: ex::copies_closure O(count(v)) incomplete
// CHECK: ex::copies_either O(1) incomplete
// CHECK: ex::copies_map O(1) incomplete
// XFAIL: ex::emplaces O(count(row))
// XFAIL: ex::pushes_list O(count(row))
// XFAIL: ex::copies_own O(count(v))
// XFAIL: ex::copies_class O(count(results.values))
// XFAIL: ex::copies_either O(count(a) + count(b))
// XFAIL: ex::copies_map O(count(m) + total(m))
// XFAIL: ex::counts_by_value O(count(rows) + total(rows))
//
// the rows of an index are not recognized as parts: this is too high
//
// XFAIL: ex::copies_by_index O(count(rows) + total(rows[...]))
//
// Each row gets the size of `w` by the assignment. The loops notice that it is not a part of `v` any more, but not that
// `row` is as long as `w`.
//
// XFAIL: ex::loops_over_assigned O(count(v)*count(w)^2)
// CHECK: ex::loops_over_assigned O(count(row)^2*count(v) + count(v)*count(w)) complete
//
// Names leave out casts and `this->`, so that two objects can have the same name. `copies_hidden` copies the member of
// the base class, and not the one of `WithHidden` that has the same name. A loop has the same gap. `replace` copies the
// member and then the parameter. There is no name yet that shows which is the member: `this->row` is as in the code.
//
// XFAIL: ex::copies_hidden O(count(d.WithText::text)) complete
// XFAIL: ex::loops_over_hidden O(count(d.WithText::text)) complete
// XFAIL: ex::Holder::replace O(count(row) + count(this->row)) complete
// control: with this name, it is clear which one it is
// CHECK: ex::copies_qualified O(count(d.WithText::text)) complete
//
// Too high as well: code that does not run, or only the first time, counts as any other, not only for copies.
//
// XFAIL: ex::copies_in_typeid O(1) complete
// XFAIL: ex::copies_in_discarded O(1) complete
// XFAIL: ex::copies_once O(count(v) + n) complete
// XFAIL: ex::copies_in_compiler O(1) complete

#include <algorithm>
#include <array>
#include <cstddef>
#include <deque>
#include <forward_list>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <memory_resource>
#include <set>
#include <string>
#include <string_view>
#include <typeinfo>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ex {
struct Slow {
    Slow(Slow const &other);
    int value;
};
struct Counted {
    int value;
};
enum class Special { value };
enum class Colour { red };
template <int> struct Tag;
template <class T> struct Allocator {
    using value_type = T;
    T *allocate(std::size_t n);
    void deallocate(T *p, std::size_t n);
    bool operator==(Allocator const &) const = default;
};
} // namespace ex

template <> struct std::allocator<ex::Colour> {
    using value_type = ex::Colour;
    ex::Colour *allocate(std::size_t n);
    void deallocate(ex::Colour *p, std::size_t n);
    void construct(ex::Colour *p, ex::Colour const &from);
    bool operator==(allocator const &) const = default;
};
template <> struct std::less<ex::Counted *> {
    bool operator()(ex::Counted const *a, ex::Counted const *b) const;
};
template <> struct std::pair<int, ex::Special> {
    pair(pair const &other);
    int first;
    ex::Special second;
};
template <int n> struct std::pair<int, ex::Tag<n> *> {
    pair(pair const &other);
    int first;
    ex::Tag<n> *second;
};
template <> class std::vector<ex::Special> {
  public:
    using value_type = ex::Special;
    vector(vector const &other);
};

namespace ex {
using Row = std::vector<int>;
using Rows = std::vector<Row>;

void constructs(Row const &v) { Row copy = v; }
void assigns(Row &v, Row const &w) { v = w; }
bool is_empty(Row v) { return v.empty(); }
bool passes(Row const &v) { return is_empty(v); }
std::size_t captures(Row const &v) {
    auto size = [v] { return v.size(); };
    return size();
}
struct Results {
    Row values;
    Row get() const { return values; }
};
void copies_text(std::string const &text) { std::string copy{text}; }
void copies_arrays(std::vector<std::array<int, 3>> const &v) { auto copy = v; }
void copies_pairs(std::vector<std::pair<int, double>> const &v) { auto copy = v; }

void copies_in_loop(Row const &v, int n) {
    for (int i = 0; i < n; ++i) {
        Row copy = v;
    }
}
void gets_in_loop(Results const &results, int n) {
    for (int i = 0; i < n; ++i) {
        results.get();
    }
}
void pushes_in_loop(Rows &rows, Row const &row, int n) {
    for (int i = 0; i < n; ++i) {
        rows.push_back(row);
    }
}
void pushes_to_front(std::deque<Row> &rows, Row const &row, int n) {
    for (int i = 0; i < n; ++i) {
        rows.push_front(row);
    }
}

void copies_rows(Rows const &rows) {
    for (auto const &row : rows) {
        Row copy = row;
    }
}
void copies_swapped_rows(Rows &rows, Row &large) {
    for (auto &row : rows) {
        row.swap(large);
        Row copy = row;
        row.swap(large);
    }
}
void copies_swapped_row_in_call(Rows &rows, Row &large) {
    for (auto &row : rows) {
        row.swap(large);
        constructs(row);
        row.swap(large);
    }
}
void copies_swapped_row_in_row(Rows &rows, Row &large) {
    for (auto &row : rows) {
        for (int x : row) {
            row.swap(large);
            constructs(row);
            row.swap(large);
        }
    }
}
void copies_first_row(Rows const &rows) {
    for (auto const &row : rows) {
        Row copy = rows[0];
    }
}
void sorts_by_captured(Row &v, Row const &keys) {
    std::sort(v.begin(), v.end(), [keys](int a, int b) { return keys[a] < keys[b]; });
}
void sorts_by_moved(Row &v, Row keys) {
    std::sort(v.begin(), v.end(), [keys = std::move(keys)](int a, int b) { return keys[a] < keys[b]; });
}
void sorts_by_reference(Row &v, Row const &keys) {
    std::sort(v.begin(), v.end(), [&keys](int a, int b) { return keys[a] < keys[b]; });
}
void visits_with_pointer(Row const &v, std::unique_ptr<int> p) {
    std::for_each(v.begin(), v.end(), [p = std::move(p)](int x) { *p += x; });
}
struct OnlyMoved {
    OnlyMoved(OnlyMoved &&other) noexcept : value(other.value) {}
    void operator()(int x) const {}
    int value;
};
void visits_with_only_moved(Row const &v, OnlyMoved &visit) { std::for_each(v.begin(), v.end(), std::move(visit)); }
void takes_rows_by_value(Rows const &rows) {
    for (auto row : rows) {
    }
}
void copies_nested(Rows const &rows) { Rows copy = rows; }
void copies_texts(std::vector<std::string> const &texts) { auto copy = texts; }
void copies_tables(std::vector<Rows> const &tables) {
    for (auto const &table : tables) {
        Rows copy = table;
    }
}

void copies_list(std::list<int> const &v) { auto copy = v; }
void copies_forward_list(std::forward_list<int> const &v) { auto copy = v; }
void copies_deque(std::deque<int> const &v) { auto copy = v; }
void copies_set(std::set<int> const &v) { auto copy = v; }
void copies_multiset(std::multiset<int, std::greater<int>> const &v) { auto copy = v; }
void copies_numbers(std::map<int, double> const &m) { auto copy = m; }
void copies_multimap(std::multimap<int, double> const &m) { auto copy = m; }

struct Job {
    Row const &input;
    Row copy = input;
};
void copies_member_default(Row const &big, Row const &input) { Job job{big}; }
void copies_and_member_default(Row const &big, Row const &input) {
    Row copy = input;
    Job job{big};
}
struct Inner {
    Row const &input;
    int number = 0;
};
int pick(Inner const &, Row) { return 0; }
struct JobWithNested {
    Row const &input;
    int number = pick(Inner{input}, input);
};
void copies_and_nested_default(Row const &big, Row const &input) {
    Row copy = input;
    JobWithNested job{big};
}
struct Copied {
    Row row;
    Copied(Copied const &) = default;
};
void copies_class_once(Copied const &object) { Copied copy = object; }
Row copied(Row const &v) { return v; }
struct JobWithCall {
    Row const &input;
    Row copy = copied(input);
};
void copies_in_default_call(Row const &big, Row const &input) { JobWithCall job{big}; }
Row defaults;
void takes_defaults(Row v = defaults);
void copies_argument_default(Row const &defaults) { takes_defaults(); }
void refers_to_defaults(Row const &v = defaults) { Row copy = v; }
void copies_default_reference(Row const &defaults) { refers_to_defaults(); }

void copy_swapped(std::string &&text, std::string &large) {
    text.swap(large);
    std::string copy = text;
}
void copies_swapped_text(std::string &large) { copy_swapped("abc", large); }
void copy_swapped_in_closure(std::string text, std::string &large) {
    [&t = text, &large] { t.swap(large); }();
    std::string copy = text;
}
void copies_swapped_in_closure(std::string const &small, std::string &large) { copy_swapped_in_closure(small, large); }
void copy_padded(std::string &&text, int n) {
    for (int i = 0; i < n; ++i) {
        text += 'x';
    }
    for (int i = 0; i < n; ++i) {
        std::string copy = text;
    }
}
void copies_padded_text(int n) { copy_padded("abc", n); }
void push_assigned(std::vector<std::string> &all, std::string &&text, std::string &large) {
    text = std::move(large);
    all.push_back(text);
}
void pushes_assigned_text(std::vector<std::string> &all, std::string &large) { push_assigned(all, "abc", large); }
struct Maker {
    std::string make() const { return "abc"; }
};
void copies_swapped_result(Maker const &maker, std::string &large) { copy_swapped(maker.make(), large); }
struct Box {
    std::string text;
    void copy_swapped_member(std::string &large) {
        text.swap(large);
        std::string copy = text;
    }
};
void copies_swapped_member(std::string &large) { Box{"abc"}.copy_swapped_member(large); }
template <class T> struct Template {
    void copy_text(std::string &&text, std::string &large) {
        text.swap(large);
        std::string copy = text;
    }
    void copy_row(Row &&row, Row &large) {
        row.swap(large);
        Row copy = row;
    }
    void copies_literal(std::string &large) { copy_text("abc", large); }
    void copies_written_list(Row &large) { copy_row({1, 2, 3}, large); }
    void copies_named(Row &row, Row &large) { copy_row(std::move(row), large); }
};
struct Base {
    virtual ~Base() = default;
    virtual void copy(Row const &v) const { Row copy = v; }
};
struct Overrider : Base {
    void copy(Row const &v) const override {}
};
void copies_in_virtual_call(Base const &base, Row const &v) { base.copy(v); }
void copies_in_recursion(Row const &v, int n) {
    Row copy = v;
    if (n > 0) {
        copies_in_recursion(v, n - 1);
    }
}
void copies_in_call(Row const &v) { constructs(v); }
void copies_two_calls_down(Row const &v) { copies_in_call(v); }
void copies_value(Row v) { Row copy = v; }
void copies_value_in_call(Row const &v) { copies_value(v); }
void copies_moved_in_call(Row &v) { copies_value(std::move(v)); }
template <class F> void calls_back(F f) { f(); }
void copies_in_lambda(Row const &v) {
    calls_back([&v] { Row copy = v; });
}

bool reads(Row const &v) { return v.empty(); }
bool reads_in_call(Row const &v) { return reads(v); }
bool reads_two_calls_down(Row const &v) { return reads_in_call(v); }
int sum(Row const &v) {
    int result = 0;
    for (int x : v) {
        result += x;
    }
    return result;
}
int sums_in_call(Row const &v) { return sum(v); }

void moves_constant(Row const &v) { Row copy = std::move(v); }
void casts_constant(Row const &v) { Row copy = static_cast<Row const &&>(v); }
void pushes_constant(Rows &rows, Row const &row) { rows.push_back(std::move(row)); }

void moves(Row &v, Row &w) {
    Row taken = std::move(v);
    v = std::move(w);
}
Row returns_local(int x) {
    Row result;
    result.push_back(x);
    return result;
}
Row returns_parameter(Row v) { return v; }
bool passes_temporary(int x) { return is_empty(returns_local(x)); }
Row const &refers(Row const &v) {
    Row const &same = v;
    return same;
}
void pushes_moved(Rows &rows, Row row) { rows.push_back(std::move(row)); }
void copies_array(std::array<int, 9> const &a) { auto copy = a; }
void copies_view(std::string_view text) { auto copy = text; }
Row returns_constant(Row &v) {
    Row const result = std::move(v);
    return result;
}
Row returns_one_of_two(Row &v, Row &w, bool first) {
    Row const a = std::move(v);
    Row const b = std::move(w);
    if (first) {
        return a;
    }
    return b;
}

void copies_unknown(std::vector<Slow> const &v) { auto copy = v; }
void copies_unknown_rows(std::vector<std::vector<Slow>> const &v) { auto copy = v; }
void own_allocator(std::vector<int, Allocator<int>> const &v) { auto copy = v; }
void own_resource(std::pmr::vector<int> const &v) { auto copy = v; }
void specialized_allocator(std::vector<Colour> const &v) { auto copy = v; }
void specialized_order(std::set<Counted *> const &v) { auto copy = v; }
void specialized_pair(std::vector<std::pair<int, Special>> const &v) { auto copy = v; }
void partly_specialized_pair(std::vector<std::pair<int, Tag<1> *>> const &v) { auto copy = v; }
void copies_words(std::set<std::string> const &v) { auto copy = v; }
void copies_hashes(std::unordered_set<int> const &v) { auto copy = v; }
void assigns_list(std::list<int> &v, std::list<int> const &w) { v = w; }
void assigns_rows(Rows &v, Rows const &w) { v = w; }
void pushes_list(std::vector<std::list<int>> &v, std::list<int> const &row) { v.push_back(row); }
void inserts_range(Row &v, Row const &w) { v.insert_range(v.begin(), w); }
void copies_end_of_text(std::string const &text) { std::string copy(text, 1); }
void copies_table(std::vector<Rows> const &tables) { auto copy = tables; }
void copies_specialized_vectors(std::vector<std::vector<Special>> const &v) { auto copy = v; }
void specialized_vector(std::vector<Special> const &v) { auto copy = v; }
struct Key {
    Row const &table;
    operator Row const &() const { return table; }
};
void converts(Key const &key) { Row copy = key; }
struct Derived : Row {
    Derived(Row const &other);
};
void moves_converted(Row const &v) { Row copy = std::move<Derived const>(v); }
void casts_converted(Row const &v) { Row copy = static_cast<Row const &>(static_cast<Derived const &>(Derived(v))); }
void copies_base(Derived const &v) { Row copy = v; }
void copies_temporary(int n) { Row copy = static_cast<Row const &>(Row(n)); }

void emplaces_end_of_text(std::vector<std::string> &texts, std::string &text) {
    texts.emplace_back(std::move(text), 1);
}
void emplaces(Rows &rows, Row const &row) { rows.emplace_back(row); }
void copies_own(std::vector<Counted> const &v) { auto copy = v; }
void copies_class(Results const &results) { Results copy = results; }
void copies_closure(Row const &v) {
    auto size = [v] { return v.size(); };
    auto copy = size;
}
void copies_either(Row const &a, Row const &b, bool first) { Row copy = first ? a : b; }
void copies_map(std::map<int, Row> const &m) { auto copy = m; }
auto counts_by_value(Rows const &rows) {
    return std::count_if(rows.begin(), rows.end(), [](Row row) { return row.empty(); });
}
void copies_by_index(Rows const &rows) {
    for (std::size_t i = 0; i < rows.size(); ++i) {
        Row copy = rows[i];
    }
}
void loops_over_assigned(Rows &v, Row const &w) {
    int sum = 0;
    for (auto &row : v) {
        row = w;
        for (int x : row) {
            for (int y : row) {
                sum += x * y;
            }
        }
        row.clear();
    }
}
struct WithText {
    std::string text;
};
struct WithHidden : WithText {
    std::string text;
};
std::string copies_hidden(WithHidden const &d) { return static_cast<WithText const &>(d).text; }
std::string copies_qualified(WithHidden const &d) { return d.WithText::text; }
int loops_over_hidden(WithHidden const &d) {
    int sum = 0;
    for (char c : static_cast<WithText const &>(d).text) {
        sum += c;
    }
    return sum;
}
struct Holder {
    Row row;
    void replace(Row const &row) {
        Row old = this->row;
        this->row = row;
    }
};
void copies_in_typeid(Row const &v) { static_cast<void>(typeid(Row(v))); }
void copies_in_discarded(Row const &v) {
    if constexpr (sizeof(int) == 1) {
        Row copy = v;
    }
}
consteval std::size_t length(std::string text) { return text.size(); }
std::size_t copies_in_compiler() {
    static constexpr std::string text = "abc";
    return length(text);
}
void copies_once(Row const &v, int n) {
    for (int i = 0; i < n; ++i) {
        static Row const copy = v;
    }
}
} // namespace ex
