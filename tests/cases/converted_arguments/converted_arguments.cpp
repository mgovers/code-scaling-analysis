// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// An argument that is converted to another class on the way gives a new object, which can have any size: `Squares` has
// n^2 elements, however many the `Row` has that it is made from. So nothing may be said in terms of the size of that
// `Row`. The new object has no name in the caller: it is only known as the parameter.
//
// CHECK: ex::by_reference O(count(walk::squares)) complete
// CHECK: ex::by_value O(count(walk_value::squares)) complete
// CHECK: ex::of_member O(count_member::squares.n) complete
// CHECK: ex::by_function O(count(walk::squares)) complete
// CHECK: ex::to_pointer O(count_pointer::row->n) complete
// CHECK: ex::in_template<ex::Row> O(count(walk::squares)) complete
// CHECK: ex::from_text O(count(walk::squares)) complete
// CHECK: ex::of_aggregate O(count(walk_triangle::triangle)) complete
// CHECK: ex::with_default O(count(walk_repeated::repeated)) complete
//
// An object that the code spells has that name:
//
// CHECK: ex::spelled O(count(Squares{...})) complete
//
// The objects that are made from the rows do not add up to the elements of all rows: it is the size of one for every
// row.
//
// CHECK: ex::for_each_row O(count(rows)*count(walk::squares)) complete
//
// Local variables are treated in the same way. What a local pointer or iterator is made from may have changed before.
//
// CHECK: ex::through_reference O(count(squares_of::squares)) complete
// CHECK: ex::swapped O(count(swap_and_walk::same->values)) complete
// CHECK: ex::before O(count(walk_before::before->values)) complete
//
// These keep the size: the same object or a copy, also if it is a cast that says so; a view of a whole container; a
// pointer to the same object; an iterator at the same place; the object that a reference wrapper refers to; and the
// elements of a list or a text. Copying is not counted, nor is making a span of a class outside the standard library.
//
// CHECK: ex::same_object O(count(row)) complete
// CHECK: ex::copied O(count(row)) incomplete
// CHECK: ex::base O(count(row)) complete
// CHECK: ex::as_span O(count(values)) complete
// CHECK: ex::spans_of_rows O(count(rows) + total(rows)) complete
// CHECK: ex::own_as_span O(count(own)) incomplete
// CHECK: ex::as_view O(count(text)) complete
// CHECK: ex::shared O(count(row->values)) incomplete
// CHECK: ex::iterators O(count(values)) complete
// CHECK: ex::wrapped O(count(values)) complete
// CHECK: ex::wrappers_of_rows O(count(rows) + total(row.get(...))) complete
// CHECK: ex::from_list O(count(list)) incomplete
// CHECK: ex::cast_view O(count(view)) incomplete
// CHECK: ex::text_as_view O(1) complete
//
// So do a pointer that does not own its object; and an `optional` or a pair, if what it holds is a copy or is made in
// one of these ways itself. Such are a pair of a map without the `const`, and a pair of iterators.
//
// CHECK: ex::in_optional O(count(*values)) incomplete
// CHECK: ex::optional_views O(count(names) + total(*name)) incomplete
// CHECK: ex::optional_of_optional O(count(*name)) incomplete
// CHECK: ex::pair_of_iterators O(count(pair.first)) complete
// CHECK: ex::pair_with_number O(count(pair.second)) incomplete
// CHECK: ex::pointers_of_map O(count(rows) + total(row.second->values)) incomplete
// CHECK: ex::moved O(count(move(...))) complete
// CHECK: ex::from_weak O(count(row->values)) incomplete
// CHECK: ex::path_of_text O(1) incomplete
// CHECK: ex::pairs_of_map O(count(map) + total(pair.second)) incomplete
// CHECK: ex::weak O(count(row.lock(...)->values)) incomplete
// CHECK: ex::unique O(count(move(...)->values)) incomplete
// CHECK: ex::wrapper_of_wrapper O(count(row.get(...))) complete
//
// The text at a pointer ends inside the array that it is in, so it is at most as long. Finding its end is not counted.
//
// CHECK: ex::buffer_as_view O(count(buffer)) incomplete
// CHECK: ex::words O(count(words) + total(words)) incomplete
// CHECK: ex::log_text O(1) incomplete
//
// But a view can be a part of a longer text, which goes on after it. A pair and an `optional` can convert what they are
// made from. An own class can convert itself to anything, and can have the name of one in the standard library.
//
// CHECK: ex::text_of_view O(count(walk_view::view)) incomplete
// CHECK: ex::text_of_span O(count(*walk_optional_view::view)) incomplete
// CHECK: ex::other_optional O(count(*walk_optional_squares::squares)) incomplete
// CHECK: ex::other_pair O(count(walk_pair::pair.second)) incomplete
// CHECK: ex::other_first O(count(walk_first::pair.first)) incomplete
// CHECK: ex::own_in_optional O(count(*walk_optional_span::span)) incomplete
// CHECK: ex::from_derived O(count(*walk_optional_base::base)) incomplete
// CHECK: ex::own_as_number O(walk_number::pair.first) incomplete
// CHECK: ex::own_in_wrapper O(count(walk_wrapper::wrapper.get(...))) complete
// CHECK: ex::own_to_span O(count(walk_span::span)) complete
// CHECK: ex::own_to_view O(count(walk_view::view)) complete
// CHECK: ex::own_to_shared O(count(walk_shared::pointer->values)) incomplete
// CHECK: ex::own_to_iterator O(count(walk_iterators::begin)) complete
// CHECK: ex::own_to_wrapper O(count(walk_wrapper::wrapper.get(...))) complete
// CHECK: ex::to_own_span O(count(walk_own_span::span)) complete
// CHECK: ex::to_own_wrapper O(count(walk_vector::vector)) complete
// CHECK: ex::to_own_path O(count(walk_path::path)) complete
// CHECK: ex::spelled_call O(count(Squares(...))) complete
//
// An iterator to the element before is not about the same element.
//
// CHECK: ex::cast_reverse O(count(walk_reverse::it->values)) complete
//
// Known gap: a conversion inside of the function that uses the new object. It is walked itself, and not `row`.
//
// XFAIL: ex::cast_in_loop O(count(Squares(...))) complete
//
// Known gap: a pointer to a base points to the same object, but `values` is another member there.
//
// XFAIL: ex::shared_base O(count(walk_shared::pointer->values)) incomplete
//
// Known gap: the members of a string see what they are given through any conversion. The text of a `Row` can be longer
// than the row.
//
// XFAIL: ex::appended O(count(string(...))) complete
// XFAIL: ex::appended_cast O(count(string(...))) complete
//
// Known gap: an object that is used as a number is still taken for the number that it is made from. This one is n^2.
//
// XFAIL: ex::squared O(n^2) complete
//
// Known gap: an iterator that a class outside the standard library makes from another one can be anywhere. This one is
// at the same place, so all of the list is walked.
//
// XFAIL: ex::own_iterators O(count(list)) incomplete

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace own { // these have n^2 elements as well, for the n of what they are made from

struct Square {
    int n;
    int const *begin() const { return nullptr; }
    int const *end() const { return begin() + n; }
};
template <typename T> struct span : Square {
    span(std::vector<T> const &values) : Square{static_cast<int>(values.size() * values.size())} {}
};
struct path : Square {
    path(std::string const &text) : Square{static_cast<int>(text.size() * text.size())} {}
};
template <typename T> struct reference_wrapper {
    std::vector<T> squares;
    int const *begin() const { return nullptr; }
    int const *end() const { return begin(); }
    operator std::vector<T> const &() const { return squares; }
};

} // namespace own

namespace ex {

struct Row {
    std::vector<int> values;
    int n;
    int const *begin() const { return values.data(); }
    int const *end() const { return values.data() + values.size(); }
    operator std::string() const { return {}; }
};
struct NamedRow : Row {};

struct Squares {
    int n;
    Squares(Row const &row) : n{row.n * row.n} {}
    Squares(char const *name) : n{name[0] * 1000} {}
    int const *begin() const { return nullptr; }
    int const *end() const { return begin() + n; }
};

struct Triangle { // of n * (n + 1) / 2 elements
    Row const &row;
    int const *begin() const { return nullptr; }
    int const *end() const { return begin() + row.n * (row.n + 1) / 2; }
};
struct Repeated {
    int n;
    Repeated(Row const &row, int times = 1000) : n{row.n * times} {}
    int const *begin() const { return nullptr; }
    int const *end() const { return begin() + n; }
};

struct Source {
    int n;
    operator Squares() const { return Squares{"source"}; }
    operator Row const *() const { return nullptr; }
};

void walk(Squares const &squares) {
    for (int x : squares)
        (void)x;
}
void walk_value(Squares squares) {
    for (int x : squares)
        (void)x;
}
void count_member(Squares const &squares) {
    for (int i = 0; i < squares.n; ++i) {
    }
}
void count_pointer(Row const *row) {
    for (int i = 0; i < row->n; ++i) {
    }
}
void walk_row(Row const &row) {
    for (int x : row)
        (void)x;
}
void walk_span(std::span<int const> span) {
    for (int x : span)
        (void)x;
}
void walk_view(std::string_view view) {
    for (char c : view)
        (void)c;
}
void walk_shared(std::shared_ptr<Row const> const &pointer) {
    for (int x : pointer->values)
        (void)x;
}
void walk_vector(std::vector<int> const &vector) {
    for (int x : vector)
        (void)x;
}
void walk_iterators(std::vector<int>::const_iterator begin, std::vector<int>::const_iterator end) {
    std::for_each(begin, end, [](int) {});
}

void by_reference(Row const &row) { walk(row); }
void by_value(Row const &row) { walk_value(row); }
void of_member(Row const &row) { count_member(row); }
void by_function(Source const &source) { walk(source); }
void to_pointer(Source const &source) { count_pointer(source); }
template <typename T> void in_template(T const &row) { walk(static_cast<Squares>(row)); }
template void in_template(Row const &);
void from_text() { walk("squares"); }
void cast_in_loop(Row const &row) {
    for (int x : static_cast<Squares>(row))
        (void)x;
}

void squares_of(Row const &row) {
    Squares const &squares = row;
    walk(squares);
}
void through_reference(Row const &row) { squares_of(row); }

void for_each_row(std::vector<Row> const &rows) {
    for (auto const &row : rows)
        walk(row);
}

void same_object(Row const &row) { walk_row(static_cast<Row const &>(row)); }
void copied(Row const &row) { walk_row(static_cast<Row>(row)); }
void base(NamedRow const &row) { walk_row(row); }
void as_span(std::vector<int> const &values) { walk_span(values); }
void spans_of_rows(std::vector<std::vector<int>> const &rows) {
    for (auto const &row : rows)
        walk_span(row);
}
struct Own {
    int const *begin() const { return first; }
    int const *end() const { return last; }
    int const *first;
    int const *last;
};
void own_as_span(Own const &own) { walk_span(own); }
void as_view(std::string const &text) { walk_view(text); }
void shared(std::shared_ptr<Row> const &row) { walk_shared(row); }
void iterators(std::vector<int> &values) { walk_iterators(values.begin(), values.end()); }
void wrapped(std::reference_wrapper<std::vector<int>> values) { walk_vector(values); }
void text_as_view() { walk_view("squares"); }
void buffer_as_view(char const (&buffer)[256]) { walk_view(buffer); }

void walk_triangle(Triangle const &triangle) {
    for (int x : triangle)
        (void)x;
}
void of_aggregate(Row const &row) { walk_triangle(static_cast<Triangle>(row)); }
void walk_repeated(Repeated const &repeated) {
    for (int x : repeated)
        (void)x;
}
void with_default(Row const &row) { walk_repeated(row); }
void spelled(Row const &row) { walk(Squares{row}); }

struct Hiding : Row {
    std::vector<int> values;
};
void shared_base(std::shared_ptr<Hiding> const &row) { walk_shared(row); }

struct Node {
    int value;
    Node *next;
};
struct Iterator {
    Node *node;
};
struct ConstIterator {
    Node const *node;
    ConstIterator(Iterator other) : node{other.node} {}
    int const &operator*() const { return node->value; }
    ConstIterator &operator++() {
        node = node->next;
        return *this;
    }
    bool operator==(ConstIterator const &other) const { return node == other.node; }
};
struct List {
    Iterator begin() { return {first}; }
    Iterator end() { return {nullptr}; }
    Node *first;
};
void walk_own(ConstIterator begin, ConstIterator end) {
    std::for_each(begin, end, [](int) {});
}
void own_iterators(List &list) { walk_own(list.begin(), list.end()); }

struct Pair {
    std::vector<int> values;
    std::vector<int> other;
};
void swap_and_walk(std::shared_ptr<Pair> const &pair) {
    pair->values.swap(pair->other);
    std::shared_ptr<Pair const> const &same = pair;
    for (int x : same->values)
        (void)x;
}
void swapped(std::shared_ptr<Pair> const &pair) { swap_and_walk(pair); }
using RowIterator = std::vector<Row>::const_iterator;
void walk_before(RowIterator const &it) {
    std::reverse_iterator<RowIterator> const before(it);
    for (int x : before->values)
        (void)x;
}
void before(RowIterator const &it) { walk_before(it); }
void walk_reverse(std::reverse_iterator<RowIterator> const &it) {
    for (int x : it->values)
        (void)x;
}
void cast_reverse(RowIterator const &it) { walk_reverse(static_cast<std::reverse_iterator<RowIterator>>(it)); }

void walk_wrapper(std::reference_wrapper<std::vector<int> const> wrapper) {
    for (int x : wrapper.get())
        (void)x;
}
void wrappers_of_rows(std::vector<std::vector<int>> const &rows) {
    for (auto const &row : rows)
        walk_wrapper(row);
}
void walk_optional(std::optional<std::vector<int>> const &optional) {
    for (int x : *optional)
        (void)x;
}
void in_optional(std::vector<int> const &values) { walk_optional(values); }
void walk_optional_squares(std::optional<Squares> const &squares) {
    for (int x : *squares)
        (void)x;
}
void walk_optional_view(std::optional<std::string_view> const &view) {
    for (char c : *view)
        (void)c;
}
void optional_views(std::vector<std::string> const &names) {
    for (auto const &name : names)
        walk_optional_view(name);
}
void optional_of_optional(std::optional<std::string> const &name) { walk_optional_view(name); }
void text_of_span(std::span<char const> text) { walk_optional_view(text.data()); }
void walk_optional_span(std::optional<std::span<int const>> const &span) {
    for (int x : *span)
        (void)x;
}
void other_optional(Row const &row) { walk_optional_squares(row); }
void walk_named(std::pair<std::string, std::vector<int>> const &pair) {
    for (int x : pair.second)
        (void)x;
}
void pairs_of_map(std::map<std::string, std::vector<int>> const &map) {
    for (auto const &pair : map)
        walk_named(pair);
}
void walk_numbered(std::pair<long, std::vector<int>> const &pair) {
    for (int x : pair.second)
        (void)x;
}
void pair_with_number(std::pair<int, std::vector<int>> const &pair) { walk_numbered(pair); }
void walk_pointer(std::pair<std::string, Row const *> const &row) {
    for (int x : row.second->values)
        (void)x;
}
void pointers_of_map(std::map<std::string, Row *> const &rows) {
    for (auto const &row : rows)
        walk_pointer(row);
}
// makes other elements from a class that is derived from it
struct Derived;
struct Base : std::vector<int> {
    Base() = default;
    Base(Derived const &derived);
};
struct Derived : Base {};
void walk_optional_base(std::optional<Base> const &base) {
    for (int x : *base)
        (void)x;
}
void from_derived(Derived const &derived) { walk_optional_base(derived); }
// a number that is not the same
struct Number {
    int n;
    operator int() const { return n * n; }
};
void walk_number(std::pair<int, int> const &pair) {
    for (int i = 0; i < pair.first; ++i) {
    }
}
void own_as_number(std::pair<Number, int> const &pair) { walk_number(pair); }
void walk_pair(std::pair<int, Squares> const &pair) {
    for (int x : pair.second)
        (void)x;
}
void walk_first(std::pair<Squares, int> const &pair) {
    for (int x : pair.first)
        (void)x;
}
void other_first(std::pair<Row, int> const &pair) { walk_first(pair); }
using Iterators = std::pair<std::vector<int>::iterator, std::vector<int>::iterator>;
void walk_iterator_pair(std::pair<std::vector<int>::const_iterator, std::vector<int>::const_iterator> const &pair) {
    std::for_each(pair.first, pair.second, [](int) {});
}
void pair_of_iterators(Iterators const &pair) { walk_iterator_pair(pair); }
void walk_moved(Row row) {
    for (int x : row)
        (void)x;
}
void moved(std::shared_ptr<Row> row) { walk_moved(std::move(*row)); }
void from_weak(std::weak_ptr<Row> const &row) { walk_shared(static_cast<std::shared_ptr<Row const>>(row)); }
void walk_parts(std::filesystem::path const &path) {
    for (auto const &part : path)
        (void)part;
}
void path_of_text() { walk_parts("a/b"); }
void other_pair(std::pair<int, Row> const &pair) { walk_pair(pair); }
void walk_weak(std::weak_ptr<Row const> const &pointer) {
    for (int x : pointer.lock()->values)
        (void)x;
}
void weak(std::shared_ptr<Row> const &row) { walk_weak(row); }
void walk_unique(std::unique_ptr<Row const> const &pointer) {
    for (int x : pointer->values)
        (void)x;
}
void unique(std::unique_ptr<Row> row) { walk_unique(std::move(row)); }
void wrapper_of_wrapper(std::reference_wrapper<std::vector<int>> row) { walk_wrapper(row); }

void words(std::vector<char const *> const &words) {
    for (char const *word : words)
        walk_view(word);
}
void log(char const *text) { walk_view(text); }
void log_text() { log("squares"); }
void text_of_view(std::string_view view) { walk_view(view.data()); }

struct Many { // of n^2 elements, characters or values, in all of its conversions
    int n;
    int const *begin() const { return nullptr; }
    int const *end() const { return begin() + n; }
    Many(char const *text) : n{text[0]} {}
    operator std::span<int const>() const { return {begin(), static_cast<std::size_t>(n) * n}; }
    operator std::string_view() const { return {nullptr, static_cast<std::size_t>(n) * n}; }
    operator std::shared_ptr<Row const>() const { return nullptr; }
    operator std::reference_wrapper<std::vector<int> const>() const { return *values; }
    std::vector<int> const *values = nullptr;
};
struct Holder {
    std::vector<int> values;
    operator std::span<int const>() const { return values; }
    operator std::vector<int> const &() const { return values; }
};
void own_to_span(Many const &many) { walk_span(many); }
void own_to_view() { walk_view(Many("squares")); }
void own_in_optional(Holder const &holder) { walk_optional_span(holder); }
void own_in_wrapper(Holder &holder) { walk_wrapper(holder); }
void own_to_shared(Many const &many) { walk_shared(many); }
void own_to_wrapper(Many const &many) { walk_wrapper(many); }
struct Position {
    std::vector<int> const *values;
    Position &operator++() { return *this; }
    operator std::vector<int>::const_iterator() const { return values[1].begin(); }
};
void own_to_iterator(Position begin, Position end) { walk_iterators(begin, end); }
void walk_own_span(own::span<int> const &span) {
    for (int x : span)
        (void)x;
}
void to_own_span(std::vector<int> const &values) { walk_own_span(values); }
void to_own_wrapper(own::reference_wrapper<int> const &wrapper) { walk_vector(wrapper); }
void walk_path(own::path const &path) {
    for (int x : path)
        (void)x;
}
void to_own_path(std::string const &text) { walk_path(text); }
void spelled_call(Row const &row) { walk(Squares(row)); }

void from_list(std::initializer_list<int> list) { walk_vector(list); }
void walk_string(std::string const &string) {
    for (char c : string)
        (void)c;
}
void cast_view(std::string_view view) { walk_string(static_cast<std::string>(view)); }

struct Square {
    int n;
    Square(int side) : n{side * side} {}
    operator int() const { return n; }
};
void count_square(Square square) {
    for (int i = 0; i < square; ++i) {
    }
}
void squared(int n) { count_square(n); }

void appended_cast(std::string &text, Row const &row) { text.append(static_cast<std::string>(row)); }
void appended(std::string &text, Row const &row) { text.append(std::string(row)); }

} // namespace ex
