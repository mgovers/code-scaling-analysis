// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The sum of two strings has the elements of both; only a number that is added to an iterator is an offset, which does
// not change what is iterated over.
//
// CHECK: ex::joined O(count(a) + count(b))
// CHECK: ex::joined_twice O(count(a) + count(b) + count(c))
// CHECK: ex::joined_argument O(count(a) + count(b))
// CHECK: ex::joined_size O(count(a) + count(b))
//
// a literal or a single character is of constant length
//
// CHECK: ex::with_literals O(count(a))
//
// all names, and the prefix once more for every name
//
// CHECK: ex::prefixed O(count(names)*count(prefix) + total(names))
//
// controls: iterators and pointers with an offset on either side
//
// CHECK: ex::offsets O(count(v))
// CHECK: ex::offset_first O(count(v))
// CHECK: ex::pointer_offsets O(n + count(p))
// CHECK: ex::template_offset_caller O(count(v))

#include <algorithm>
#include <string>
#include <vector>

namespace ex {
long sum(std::string const &text) {
    long result = 0;
    for (char c : text) {
        result += c;
    }
    return result;
}

long joined(std::string const &a, std::string const &b) {
    long result = 0;
    for (char c : a + b) {
        result += c;
    }
    return result;
}
long joined_twice(std::string const &a, std::string const &b, std::string const &c) {
    long result = 0;
    for (char x : a + b + c) {
        result += x;
    }
    return result;
}
long joined_argument(std::string const &a, std::string const &b) { return sum(a + b); }
int count_to(std::size_t n) {
    int result = 0;
    for (std::size_t i = 0; i < n; ++i) {
        ++result;
    }
    return result;
}
int joined_size(std::string const &a, std::string const &b) { return count_to((a + b).size()); }
long with_literals(std::string const &a) { return sum("<" + a + '>'); }
long prefixed(std::string const &prefix, std::vector<std::string> const &names) {
    long result = 0;
    for (auto const &name : names) {
        for (char c : prefix + name) {
            result += c;
        }
    }
    return result;
}

void offsets(std::vector<int> &v) { std::fill(v.begin() + 1, v.end() - 1, 0); }
void offset_first(std::vector<int> &v) { std::fill(1 + v.begin(), v.end(), 0); }
void pointer_offsets(int *p, int n) {
    std::fill(p + 1, p + n, 0);
    for (int i = 0; i < n; ++i) {
        p[i] = 0;
    }
}
template <class Range, class Offset> void template_offset(Range &range, Offset offset) {
    std::fill(range.begin() + offset, range.end(), 0);
}
void template_offset_caller(std::vector<int> &v) { template_offset(v, 1); }
} // namespace ex
