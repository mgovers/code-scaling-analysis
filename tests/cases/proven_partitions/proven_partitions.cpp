// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The parts that a loop walks only add up to the total if it never comes back to one, and if each is stored, instead of
// computed from the counter. If not, every iteration can walk the largest part.
//
// The counter is set back, or stays where it is, so a row can be walked again. How often is not known.
//
// CHECK: ex::set_back O(iter@N*ptr[...]) incomplete
// CHECK: ex::one_back O(iter@N*ptr[...]) incomplete
// CHECK: ex::stays O(iter@N*ptr[...]) incomplete
//
// The same row for several counters, or for several elements of `order`. Every row twice is still at most twice all of
// them, but the analysis does not count how often it comes back to one.
//
// XFAIL: ex::every_row_twice O(n + total(ptr[...]))
// CHECK: ex::every_row_twice O(n*ptr[...]) complete
// CHECK: ex::short_index O(n*ptr[...]) complete
// CHECK: ex::short_parameter O(iter@N*n) incomplete
// CHECK: ex::in_order O(count(order)*ptr[...]) complete
//
// Every i starts again at the first rows of `b`: together at most all of `a` times the longest row of `b`
//
// CHECK: ex::first_rows O(b[...]*total(a[...]) + n) complete
//
// The same with other ways to come back to the first rows: the first a[i] items, windows of them that overlap, and an
// index that starts at 0 again for each row
//
// CHECK: ex::first_items O(count(p->own)*total(first + a[...]) + n) complete
// CHECK: ex::overlapping O(count(row)*total(rows.subspan(...)) + n) complete
// CHECK: ex::moving_start O(count(p->own)*total(first + ptr[...]) + n) complete
// CHECK: ex::within_row O(len[...]*total(ptr[...]) + n) complete
//
// What is added to the index goes down as fast as the counter goes up: always the same row
//
// CHECK: ex::same_place O(n*ptr[...]) complete
// CHECK: ex::same_sum O(n*ptr[...]) complete
//
// The loop makes every row n long itself, in the last one through a member that a function reads
//
// CHECK: ex::written O(a[...]*n) complete
// CHECK: ex::written_by_name O(a[...]*n) complete
// CHECK: ex::written_member O(iter@N*n) incomplete
//
// The same for the element that the loop has a variable for: itself, for a function that is called, or by exchanging it
// with a longer row for as long as it is used
//
// CHECK: ex::written_element O(count(items)*count(views::iota(...))) complete
// CHECK: ex::written_for_call O(count(items)*item.degree) complete
// CHECK: ex::exchanged O(count(row)*count(rows)) complete
//
// CHECK: ex::written_by_view O(count(a | views::reverse)*n + count(views::iota(...))*n) complete
//
// Gap: written by another name
//
// XFAIL: ex::written_by_other_name O(m->ptr[...]*n) complete
//
// A row that starts before the pointer can have any length.
//
// CHECK: ex::before_pointer O(count(span(...))*n) complete
//
// Different numbers can be the same key. Only the name says what a function of another class or comparison does.
//
// CHECK: ex::by_key O(count(rows.at(...))*n + log(count(rows))*n) complete
// CHECK: ex::own_subspan O(count(all.subspan(...))*n) complete
// CHECK: ex::by_comparison O(iter@N*n) incomplete
// CHECK: ex::least_of_list O(iter@N*n) incomplete
//
// Gap: all pointers can lead to the same rows, and then this is as often the longest row as there are rows in all.
//
// XFAIL: ex::pointers O(count(ps) + count(row)*total(*p)) complete
// XFAIL: ex::shared_pointers O(count(ps) + count(row)*total(*p)) complete
//
// Rows that all start at the same place, given by their length
//
// CHECK: ex::same_start O(count(row)*total(span(...)) + n) complete
//
// The function can go on to other rows from the one that it gets the address of.
//
// CHECK: ex::rows_by_address O(count(&row)*count(rows)) incomplete
// CHECK: ex::by_moved_address O(count(*sum_of_other::row)*count(rows)) complete
//
// A constant that is defined by its own size, as an offset
//
// CHECK: ex::own_size O(n + total(a[...])) complete
//
// Ranges that are computed: the first i elements, windows of `size` elements, and n times the same
//
// CHECK: ex::prefixes O(count(prefix(...))*n) complete
// CHECK: ex::windows O(count(v | views::slide(...))*count(window)) complete
// CHECK: ex::same_again O(count(row)*count(views::repeat(...)))
// from every element to the end, of which only the first one is the whole of `v`
// CHECK: ex::suffixes O(count(place)*count(v)) complete
// a class with a `[]` that computes, and a member that all elements share
// CHECK: ex::computed O(iter@N*n) incomplete
// CHECK: ex::shared O(count(item.shared)*count(items)) complete
//
// Zipped with something else, the same row for several elements of `order`. The loop sets its own number back. The
// index of an inner `enumerate` starts at 0 again for each row, unlike the elements.
//
// CHECK: ex::zipped_order O(count(views::zip(...))*ptr[...]) complete
// CHECK: ex::number_set_back O(count(views::iota(...))*ptr[...]) complete
// CHECK: ex::inner_index O(count(planes) + ptr[...]*total(views::enumerate(...))) complete
//
// Parts that are each walked once, which is not seen: the pairs `ends[2 * i]` and `ends[2 * i + 1]`, and a function
// that does more than select an element
//
// XFAIL: ex::pairs O(n + total(ends[...]))
// CHECK: ex::pairs O(ends[...]*n) complete
// XFAIL: ex::checked O(n + total(ends[...]))
// CHECK: ex::checked O(iter@N*n) incomplete
//
// controls: rows that are each walked once. Counting down does not change that.
//
// CHECK: ex::rows_down O(iter@N + total(ptr[...]))
// CHECK: ex::rows_from O(n + total(ptr[...])) complete
// CHECK: ex::rows_by_index O(count(rows) + total(rows[...])) complete
// CHECK: ex::rows_in_items O(count(items) + total(items[...].own)) complete
// CHECK: ex::slices O(n + total(data.subspan(...))) complete
// CHECK: ex::by_accessor O(m.n + total(m.end(...))) complete
// CHECK: ex::by_other_name O(m.n + total(starts[...])) complete
// CHECK: ex::by_iterator O(count(m) + total(it->second)) complete
// CHECK: ex::between_pointers O(n + total(data + ptr[...])) complete
// CHECK: ex::by_pointer O(last + total(p->own)) complete
// CHECK: ex::own_container O(count(own) + total(own)) complete
// CHECK: ex::by_number O(count(views::iota(...)) + total(ptr[...])) complete
// a view that pairs each row, or its number, with something else
// CHECK: ex::zipped O(count(views::zip(...)) + total(row)) complete
// CHECK: ex::numbered O(count(views::enumerate(...)) + total(i)) complete
// CHECK: ex::inner_rows O(count(planes) + total(row) + total(views::enumerate(...))) complete
// rows of rows: `outer[i]` to `outer[i + 1]` are other numbers for every i
// CHECK: ex::two_levels O(n + total(inner[...]) + total(outer[...])) complete
// CHECK: ex::two_levels_of_numbers O(n + total(inner[...]) + total(views::iota(...))) complete
// the loop may change the elements of a row, and other members of an item
// CHECK: ex::cleared O(count(rows) + total(rows[...])) complete
// CHECK: ex::marked O(n + total(items[...].degree)) complete
// CHECK: ex::summed O(count(rows) + total(rows)) complete
// what may be written, but is not: a view copies its numbers, and only gives the elements of a container
// CHECK: ex::changeable_ends O(n + total(views::iota(...))) complete
// CHECK: ex::changeable_backwards O(n + total(views::iota(...) | views::reverse)) complete
// CHECK: ex::changeable_shared O(n + total(views::iota(...))) complete
// CHECK: ex::changeable_row O(count(rows) + total(row | views::reverse)) complete
// CHECK: ex::changeable_span O(count(rows) + total(span(...))) complete
// through a shared pointer, which gets its operators from a base class in libstdc++
// CHECK: ex::through_shared O(m->n + total(m->ptr[...])) complete
// CHECK: ex::shared_rows O(count(rows) + total(rows)) complete
// CHECK: ex::by_address O(count(rows) + total(row)) complete
// CHECK: ex::size_by_address O(count(rows) + total(rows)) complete
// CHECK: ex::local_pointer O(n + total(p[...])) complete
// CHECK: ex::moved_pointer O(n*p[...]) complete
// CHECK: ex::between_addresses O(n + total(span(...))) complete
// rows by their number: `total(span(...))` stands for the rows and for what is in them
// CHECK: ex::by_length O(n + total(span(...))) complete
// what else a template does with the object is not known yet
// CHECK: ex::Pattern::walk O(n_*unknown(ex::Pattern::reset) + total(ptr_[...])) incomplete
// CHECK: ex::three_indices O(count(planes) + total(planes[...]) + total(planes[...][...])) complete

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <numeric>
#include <ranges>
#include <span>
#include <vector>

namespace ex {
using Row = std::vector<int>;
using Rows = std::vector<Row>;

void set_back(int const *ptr, bool const *again, int n) {
    for (int row = 0; row < n; ++row) {
        for (int k = ptr[row]; k < ptr[row + 1]; ++k) {
        }
        if (again[row]) {
            row = 0;
        }
    }
}
void one_back(int const *ptr, bool const *again, int n) {
    for (int row = 0; row < n; ++row) {
        for (int k = ptr[row]; k < ptr[row + 1]; ++k) {
        }
        if (again[row]) {
            --row;
        }
    }
}
void stays(int const *ptr, bool const *again, int n) {
    for (int row = 0; row < n;) {
        for (int k = ptr[row]; k < ptr[row + 1]; ++k) {
        }
        if (!again[row]) {
            ++row;
        }
    }
}

void every_row_twice(int const *ptr, int n) {
    for (int i = 0; i < n; ++i) {
        for (int k = ptr[i / 2]; k < ptr[i / 2 + 1]; ++k) {
        }
    }
}
void short_index(int const *ptr, int n) {
    for (int i = 0; i < n; ++i) {
        for (int k = 0; k < ptr[static_cast<unsigned char>(i)]; ++k) {
        }
    }
}
struct Short {
    int const *ptr;
    int end(unsigned char row) const { return ptr[row]; }
};
void short_parameter(Short const &ends, int n) {
    for (int i = 0; i < n; ++i) {
        for (int k = 0; k < ends.end(i); ++k) {
        }
    }
}
void in_order(int const *ptr, std::vector<int> const &order) {
    for (int row : order) {
        for (int k = ptr[row]; k < ptr[row + 1]; ++k) {
        }
    }
}
void first_rows(int const *a, int const *b, int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < a[i]; ++j) {
            for (int k = 0; k < b[j]; ++k) {
            }
        }
    }
}
void written(int *a, int n) {
    for (int i = 0; i < n; ++i) {
        a[i] = n;
        for (int j = 0; j < a[i]; ++j) {
        }
    }
}

void written_by_name(std::vector<int> &a, int n) {
    for (int i = 0; i < n; ++i) {
        int &length = a[i];
        length = n;
        for (int j = 0; j < a[i]; ++j) {
        }
    }
}
struct Lengths {
    std::vector<int> all;
    int length(int i) const { return all[i]; }
};
void written_member(Lengths &lengths, int n) {
    for (int i = 0; i < n; ++i) {
        lengths.all[i] = n;
        for (int j = 0; j < lengths.length(i); ++j) {
        }
    }
}
void own_size(int const *a, int n) {
    for (int i = 0; i < n; ++i) {
        int const m = sizeof(m);
        for (int j = 0; j < a[i + m]; ++j) {
        }
    }
}
void within_row(int const *ptr, int const *len, int n) {
    for (int i = 0; i < n; ++i) {
        for (int k = ptr[i]; k < ptr[i + 1]; ++k) {
            for (int j = 0; j < len[k - ptr[i]]; ++j) {
            }
        }
    }
}
void same_place(int const *ptr, std::vector<int> stack, int n) {
    for (int i = 0; i < n; ++i) {
        for (int k = 0; k < ptr[i + stack.size()]; ++k) {
        }
        stack.pop_back();
    }
}
void same_sum(int const *ptr, int n) {
    for (int i = 0; i < n; ++i) {
        int const back = -i;
        for (int k = 0; k < ptr[i + back]; ++k) {
        }
    }
}

std::span<int const> prefix(Row const &v, int i) { return {v.data(), v.data() + i}; }
int prefixes(Row const &v, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (int x : prefix(v, i)) {
            sum += x;
        }
    }
    return sum;
}
int windows(std::span<int const> v, int size) {
    int sum = 0;
    for (auto window : v | std::views::slide(size)) {
        for (int x : window) {
            sum += x;
        }
    }
    return sum;
}
int same_again(Row const &v, int n) {
    int sum = 0;
    for (auto const &row : std::views::repeat(v, n)) {
        for (int x : row) {
            sum += x;
        }
    }
    return sum;
}
int suffixes(Row const &v, Row::const_iterator first) {
    int found = 0;
    for (auto place = first; place != v.end(); ++place) {
        found += std::find(place, v.end(), 3) != v.end() ? 1 : 0;
    }
    return found;
}
struct Counting {
    int operator[](int i) const { return i; }
};
void computed(Counting const &lengths, int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < lengths[i]; ++j) {
        }
    }
}
struct Item {
    static Row shared;
    Row own;
};
int first_items(Item const *first, int const *a, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (Item const *p = first; p != first + a[i]; ++p) {
            for (int x : p->own) {
                sum += x;
            }
        }
    }
    return sum;
}
int moving_start(Item const *first, int const *ptr, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (Item const *p = first + ptr[i]; p != first + ptr[i + 1]; ++p) {
            for (int x : p->own) {
                sum += x;
            }
        }
        first -= ptr[1];
    }
    return sum;
}
int overlapping(std::span<Row const> rows, int const *from, int const *length, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (Row const &row : rows.subspan(from[i], length[i])) {
            for (int x : row) {
                sum += x;
            }
        }
    }
    return sum;
}
int shared(std::vector<Item> const &items) {
    int sum = 0;
    for (auto const &item : items) {
        for (int x : item.shared) {
            sum += x;
        }
    }
    return sum;
}

void pairs(int const *ends, int n) {
    for (int i = 0; i < n; ++i) {
        for (int k = ends[2 * i]; k < ends[2 * i + 1]; ++k) {
        }
    }
}
int zipped(Rows const &rows, Row const &weights) {
    int sum = 0;
    for (auto const &[row, weight] : std::views::zip(rows, weights)) {
        for (int x : row) {
            sum += x * weight;
        }
    }
    return sum;
}
void zipped_order(int const *ptr, Row const &order, Row const &weights) {
    for (auto const &[row, weight] : std::views::zip(order, weights)) {
        for (int k = ptr[row]; k < ptr[row + 1]; ++k) {
        }
    }
}
void number_set_back(int const *ptr, int n) {
    for (int row : std::views::iota(0, n)) {
        row = 0;
        for (int k = ptr[row]; k < ptr[row + 1]; ++k) {
        }
    }
}
void numbered(int const *ptr, Row const &weights) {
    for (auto const &[i, weight] : std::views::enumerate(weights)) {
        for (int k = ptr[i]; k < ptr[i + 1]; ++k) {
        }
    }
}
void inner_index(std::vector<Rows> const &planes, int const *ptr) {
    for (auto const &rows : planes) {
        for (auto const &[i, row] : std::views::enumerate(rows)) {
            for (int k = ptr[i]; k < ptr[i + 1]; ++k) {
            }
        }
    }
}
int inner_rows(std::vector<Rows> const &planes) {
    int sum = 0;
    for (auto const &rows : planes) {
        for (auto const &[i, row] : std::views::enumerate(rows)) {
            for (int x : row) {
                sum += x;
            }
        }
    }
    return sum;
}
struct Part {
    int first;
    int last;
    int degree;
};
void written_element(std::vector<Part> &items, int n) {
    for (Part &item : items) {
        item.last = item.first + n;
        for ([[maybe_unused]] int const k : std::views::iota(item.first, item.last)) {
        }
    }
}
void walk(Part const &item) {
    for (int k = 0; k < item.degree; ++k) {
    }
}
void written_for_call(std::vector<Part> &items, int n) {
    for (Part &item : items) {
        item.degree = n;
        walk(item);
    }
}
int exchanged(Rows &rows, Row &large) {
    int sum = 0;
    for (Row &row : rows) {
        row.swap(large);
        for (int x : row) {
            sum += x;
        }
        row.swap(large);
    }
    return sum;
}
int by_key(std::map<unsigned char, Row> const &rows, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (int x : rows.at(i)) {
            sum += x;
        }
    }
    return sum;
}
struct Whole {
    std::span<int const> data;
    std::span<int const> subspan(int /*from*/, int /*length*/) const { return data; }
};
int own_subspan(Whole const &all, int const *ptr, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (int x : all.subspan(ptr[i], ptr[i + 1] - ptr[i])) {
            sum += x;
        }
    }
    return sum;
}
void by_comparison(int const *a, int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < std::min(a[i], n, std::greater<>{}); ++j) {
        }
    }
}
void least_of_list(int n, std::greater<> larger) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < std::min({i, n}, larger); ++j) {
        }
    }
}
int pointers(std::vector<Rows const *> const &ps) {
    int sum = 0;
    for (Rows const *p : ps) {
        for (Row const &row : *p) {
            for (int x : row) {
                sum += x;
            }
        }
    }
    return sum;
}
int shared_pointers(std::vector<std::shared_ptr<Rows>> const &ps) {
    int sum = 0;
    for (auto const &p : ps) {
        for (Row const &row : *p) {
            for (int x : row) {
                sum += x;
            }
        }
    }
    return sum;
}
struct Counts {
    std::vector<int> ptr;
    int n;
};
void through_shared(std::shared_ptr<Counts const> const &m) {
    for (int i = 0; i < m->n; ++i) {
        for (int k = m->ptr[i]; k < m->ptr[i + 1]; ++k) {
        }
    }
}
int shared_rows(std::vector<std::shared_ptr<Row>> const &rows) {
    int sum = 0;
    for (auto const &row : rows) {
        for (int x : *row) {
            sum += x;
        }
    }
    return sum;
}
int sum_of(Row const *row) {
    int sum = 0;
    for (int x : *row) {
        sum += x;
    }
    return sum;
}
int by_address(Rows const &rows) {
    int sum = 0;
    for (Row const &row : rows) {
        sum += sum_of(&row);
    }
    return sum;
}
std::size_t steps_in(Row const *row) {
    std::size_t steps = 0;
    for (std::size_t i = 0; i < row->size(); ++i) {
        ++steps;
    }
    return steps;
}
std::size_t size_by_address(Rows &rows) {
    std::size_t steps = 0;
    for (Row &row : rows) {
        steps += steps_in(&row);
    }
    return steps;
}
int count_from(Row const *first, int length) {
    return std::accumulate(first, first + length, 0, [](int sum, Row const &) { return sum + 1; });
}
int rows_by_address(Rows const &rows, int length) {
    int sum = 0;
    for (Row const &row : rows) {
        sum += count_from(&row, length);
    }
    return sum;
}
void changeable_ends(std::vector<int> &ptr, int n) {
    for (int i = 0; i < n; ++i) {
        for ([[maybe_unused]] int const k : std::views::iota(ptr[i], ptr[i + 1])) {
        }
    }
}
void changeable_backwards(int *ptr, int n) {
    for (int i = 0; i < n; ++i) {
        for ([[maybe_unused]] int const k : std::views::iota(ptr[i], ptr[i + 1]) | std::views::reverse) {
        }
    }
}
void changeable_shared(std::shared_ptr<Counts> const &m, int n) {
    for (int i = 0; i < n; ++i) {
        for ([[maybe_unused]] int const k : std::views::iota(m->ptr[i], m->ptr[i + 1])) {
        }
    }
}
void changeable_row(Rows &rows) {
    for (Row &row : rows) {
        for (int &x : row | std::views::reverse) {
            ++x;
        }
    }
}
void changeable_span(Rows &rows) {
    for (Row &row : rows) {
        for (int &x : std::span<int>(row)) {
            ++x;
        }
    }
}
void written_by_view(std::vector<int> &a, int n) {
    for (int i = 0; i < n; ++i) {
        for (int &x : a | std::views::reverse) {
            x = n;
        }
        for ([[maybe_unused]] int const k : std::views::iota(0, a[i])) {
        }
    }
}
void written_by_other_name(std::shared_ptr<Counts> const &m, int n) {
    auto &same = *m;
    for (int i = 0; i < n; ++i) {
        for (int k = 0; k < m->ptr[i]; ++k) {
        }
        same.ptr[i + 1] = n;
    }
}
int before_pointer(int const *data, int const *ptr, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (int x : std::span<int const>(&data[-n], &data[ptr[i]])) {
            sum += x;
        }
    }
    return sum;
}
int sum_of_other(Row const *row, int distance) {
    row += distance;
    int sum = 0;
    for (int x : *row) {
        sum += x;
    }
    return sum;
}
int by_moved_address(Rows const &rows, int distance) {
    int sum = 0;
    for (Row const &row : rows) {
        sum += sum_of_other(&row, --distance);
    }
    return sum;
}
void local_pointer(std::vector<int> const &ptr, int n) {
    for (int i = 0; i < n; ++i) {
        int const *p = ptr.data();
        for (int k = p[i]; k < p[i + 1]; ++k) {
        }
    }
}
void moved_pointer(int const *ends, int n) {
    for (int i = 0; i < n; ++i) {
        int const *p = ends + n;
        p -= i;
        for (int k = 0; k < p[i]; ++k) {
        }
    }
}
int between_addresses(int const *data, int const *ptr, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (int x : std::span<int const>(&data[ptr[i]], &data[ptr[i + 1]])) {
            sum += x;
        }
    }
    return sum;
}
int same_start(Row const *rows, int const *ptr, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (Row const &row : std::span(rows, ptr[i + 1] - ptr[i])) {
            for (int x : row) {
                sum += x;
            }
        }
    }
    return sum;
}
int by_length(Row const *rows, int const *ptr, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (Row const &row : std::span(rows + ptr[i], ptr[i + 1] - ptr[i])) {
            for (int x : row) {
                sum += x;
            }
        }
    }
    return sum;
}
struct Summed {
    Row values;
    int sum;
    auto begin() const { return values.begin(); }
    auto end() const { return values.end(); }
};
void summed(std::vector<Summed> &rows) {
    for (Summed &row : rows) {
        row.sum = 0;
        for (int x : row) {
            row.sum += x;
        }
    }
}
template <class T> struct Pattern {
    int n_;
    std::vector<int> ptr_;
    void reset(T *data);
    void walk(T *data) {
        for (int row = 0; row < n_; ++row) {
            reset(data);
            for (int k = ptr_[row]; k < ptr_[row + 1]; ++k) {
            }
        }
    }
};
struct Checked {
    int const *data;
    int size;
    int operator[](int i) const {
        assert(i < size);
        return data[i];
    }
};
void checked(Checked const &ends, int n) {
    for (int i = 0; i < n; ++i) {
        for (int k = ends[i]; k < ends[i + 1]; ++k) {
        }
    }
}

void rows_down(int const *ptr, int n) {
    for (int row = n - 1; row >= 0; --row) {
        for (int k = ptr[row]; k < ptr[row + 1]; ++k) {
        }
    }
}
void rows_from(int const *ptr, int first, int n) {
    for (int i = 0; i < n; ++i) {
        for (int k = ptr[first + i]; k < ptr[first + i + 1]; ++k) {
        }
    }
}
void rows_by_index(Rows const &rows) {
    for (std::size_t i = 0; i < rows.size(); ++i) {
        for (std::size_t j = 0; j < rows[i].size(); ++j) {
        }
    }
}
int rows_in_items(std::vector<Item> const &items) {
    int sum = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        for (int x : items[i].own) {
            sum += x;
        }
    }
    return sum;
}
int slices(std::span<int const> data, int const *ptr, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (int x : data.subspan(ptr[i], ptr[i + 1] - ptr[i])) {
            sum += x;
        }
    }
    return sum;
}
struct Matrix {
    int n;
    Row starts;
    int end(int row) const { return starts[row + 1]; }
};
void by_accessor(Matrix const &m) {
    for (int row = 0; row < m.n; ++row) {
        for (int k = m.starts[row]; k < m.end(row); ++k) {
        }
    }
}
void by_other_name(Matrix const &m) {
    for (int row = 0; row < m.n; ++row) {
        auto const &starts = m.starts;
        for (int k = starts[row]; k < starts[row + 1]; ++k) {
        }
    }
}
int by_iterator(std::map<int, Row> const &m) {
    int sum = 0;
    for (auto it = m.begin(); it != m.end(); ++it) {
        for (int x : it->second) {
            sum += x;
        }
    }
    return sum;
}
int between_pointers(int const *data, int const *ptr, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        for (int const *p = data + ptr[i]; p != data + ptr[i + 1]; ++p) {
            sum += *p;
        }
    }
    return sum;
}
int by_pointer(Item const *first, Item const *last) {
    int sum = 0;
    for (auto const *p = first; p != last; ++p) {
        for (int x : p->own) {
            sum += x;
        }
    }
    return sum;
}
struct Own {
    Rows rows;
    auto begin() const { return rows.begin(); }
    auto end() const { return rows.end(); }
};
int own_container(Own const &own) {
    int sum = 0;
    for (auto const &row : own) {
        for (int x : row) {
            sum += x;
        }
    }
    return sum;
}
void by_number(int const *ptr, int n) {
    for (int row : std::views::iota(0, n)) {
        for (int k = ptr[row]; k < ptr[row + 1]; ++k) {
        }
    }
}
void two_levels(int const *outer, int const *inner, int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = outer[i]; j < outer[i + 1]; ++j) {
            for (int k = inner[j]; k < inner[j + 1]; ++k) {
            }
        }
    }
}
void two_levels_of_numbers(int const *outer, int const *inner, int n) {
    for (int i = 0; i < n; ++i) {
        for (int j : std::views::iota(outer[i], outer[i + 1])) {
            for (int k = inner[j]; k < inner[j + 1]; ++k) {
            }
        }
    }
}
void cleared(Rows &rows) {
    for (std::size_t i = 0; i < rows.size(); ++i) {
        for (std::size_t j = 0; j < rows[i].size(); ++j) {
            rows[i][j] = 0;
        }
    }
}
struct Node {
    int degree;
    bool isSeen;
};
void marked(Node *items, int n) {
    for (int i = 0; i < n; ++i) {
        items[i].isSeen = true;
        for (int j = 0; j < items[i].degree; ++j) {
        }
    }
}
int three_indices(std::vector<Rows> const &planes) {
    int sum = 0;
    for (std::size_t i = 0; i < planes.size(); ++i) {
        for (std::size_t j = 0; j < planes[i].size(); ++j) {
            for (std::size_t k = 0; k < planes[i][j].size(); ++k) {
                sum += planes[i][j][k];
            }
        }
    }
    return sum;
}
} // namespace ex
