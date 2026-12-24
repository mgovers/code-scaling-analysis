// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Copying a container of the standard library takes one step for each of its elements, if copying one of those is
// constant. It costs the same as a loop over them, wherever the copy is: `v` has count(v) elements, and the rows of
// `rows` have total(rows) together.
//
// CHECK: ex::constructs O(count(v)) complete
// CHECK: ex::assigns O(count(w)) complete
// CHECK: ex::passes O(count(v)) complete
// CHECK: ex::captures O(count(v)) complete
// CHECK: ex::Results::get O(count(values)) complete
// CHECK: ex::copies_text O(count(text)) complete
//
// n times, all of it: this looks linear if the copy is not counted
//
// CHECK: ex::copies_in_loop O(count(v)*n) complete
// CHECK: ex::gets_in_loop O(count(values)*n) complete
// CHECK: ex::pushes_in_loop O(count(row)*n) complete
// CHECK: ex::emplaces_in_loop O(count(row)*n) complete
//
// each row once
//
// CHECK: ex::copies_rows O(count(rows) + total(rows)) complete
// CHECK: ex::takes_rows_by_value O(count(rows) + total(rows)) complete
//
// all rows at once, which costs the same. Destroying the copy is not counted: it takes a step for each row.
//
// CHECK: ex::copies_nested O(count(rows) + total(rows)) incomplete
// CHECK: ex::copies_texts O(count(texts) + total(texts)) incomplete
//
// the same for each table: all tables, all of their rows, and all that is in those
//
// CHECK: ex::copies_tables O(count(tables) + total(table) + total(tables)) incomplete
//
// a constant cannot be moved from: this copies it, also if the function takes a `const &&`
//
// CHECK: ex::moves_constant O(count(v)) complete
// CHECK: ex::emplaces_constant O(count(row)) complete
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
// each row in turn is swapped with `large` when it is copied: that is not total(rows). An element that is not constant
// is only listed.
//
// CHECK: ex::copies_swapped_rows O(count(rows)) incomplete
//
// Not proven, so only listed: code of the user can run for each element or allocation, or there is more to do than to
// go through the elements. A table of hashes can be much larger than what is in it, and assigning to a list or to rows
// destroys what was in it.
//
// CHECK: ex::copies_unknown O(1) incomplete
// CHECK: ex::copies_unknown_rows O(1) incomplete
// CHECK: ex::own_allocator O(1) incomplete
// CHECK: ex::own_resource O(1) incomplete
// CHECK: ex::specialized_allocator O(1) incomplete
// CHECK: ex::specialized_order O(1) incomplete
// CHECK: ex::copies_hashes O(1) incomplete
// CHECK: ex::assigns_list O(1) incomplete
// CHECK: ex::assigns_rows O(1) incomplete
// CHECK: ex::specialized_vector O(unknown(std::vector::vector)) incomplete
//
// an object that is converted to a container has another size than the container
//
// CHECK: ex::converts O(1) incomplete
//
// known gaps, which are only listed too: a class with a container in it, one of two containers, a container in a map,
// and a parameter by value of a function that an algorithm calls
//
// XFAIL: ex::copies_class O(count(results.values))
// XFAIL: ex::copies_either O(count(a) + count(b))
// XFAIL: ex::copies_map O(count(m) + total(m))
// XFAIL: ex::counts_by_value O(count(rows) + total(rows))
//
// the rows of an index are not recognized as parts: this is too high
//
// XFAIL: ex::copies_by_index O(count(rows) + total(rows[...]))

#include <algorithm>
#include <array>
#include <cstddef>
#include <list>
#include <map>
#include <memory>
#include <memory_resource>
#include <set>
#include <string>
#include <string_view>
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
struct Special {
    int value;
};
template <class T> struct Allocator {
    using value_type = T;
    T *allocate(std::size_t n);
    void deallocate(T *p, std::size_t n);
    bool operator==(Allocator const &) const = default;
};
} // namespace ex

template <> struct std::allocator<ex::Counted> {
    using value_type = ex::Counted;
    ex::Counted *allocate(std::size_t n);
    void deallocate(ex::Counted *p, std::size_t n);
    void construct(ex::Counted *p, ex::Counted const &from);
    bool operator==(allocator const &) const = default;
};
template <> struct std::less<ex::Counted *> {
    bool operator()(ex::Counted const *a, ex::Counted const *b) const;
};
template <> class std::vector<ex::Special> {
  public:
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
void emplaces_in_loop(Rows &rows, Row const &row, int n) {
    for (int i = 0; i < n; ++i) {
        rows.emplace_back(row);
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

void moves_constant(Row const &v) { Row copy = std::move(v); }
void emplaces_constant(Rows &rows, Row const &row) { rows.emplace_back(std::move(row)); }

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
void specialized_allocator(std::vector<Counted> const &v) { auto copy = v; }
void specialized_order(std::set<Counted *> const &v) { auto copy = v; }
void copies_hashes(std::unordered_set<int> const &v) { auto copy = v; }
void assigns_list(std::list<int> &v, std::list<int> const &w) { v = w; }
void assigns_rows(Rows &v, Rows const &w) { v = w; }
void specialized_vector(std::vector<Special> const &v) { auto copy = v; }
struct Key {
    Row const &table;
    operator Row const &() const { return table; }
};
void converts(Key const &key) { Row copy = key; }

void copies_class(Results const &results) { Results copy = results; }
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
} // namespace ex
