// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What an algorithm calls with an element makes its own copy of it if the parameter is not a reference. There is no
// expression for that in the code, but it costs the same as in a call that is written out.
//
// that copies each text once, which has a size; for the others the copy is only listed
// CHECK: ex::written_out O(count(v) + total(v)) complete
//
// CHECK: ex::by_lambda O(count(v)) incomplete
// CHECK: ex::by_generic_lambda O(count(v)) incomplete
// CHECK: ex::by_variable O(count(v)) incomplete
// CHECK: ex::by_function O(count(v)) incomplete
// CHECK: ex::by_object O(count(v)) incomplete
// CHECK: ex::by_template_object O(count(v)) incomplete
// CHECK: ex::by_rows O(count(v)) incomplete
// CHECK: ex::by_shared O(count(v)) complete
// own classes: which function runs is known
// CHECK: ex::copied O(count(v)*unknown(ex::work)) incomplete
// CHECK: ex::copied_from_mutable O(count(v)*unknown(ex::work)) incomplete
// CHECK: ex::destroyed O(count(v)*unknown(ex::work)) incomplete
// CHECK: ex::copied_member O(count(v)*unknown(ex::work)) incomplete
// CHECK: ex::copied_size O(count(v)*unknown(ex::Buffer::Buffer)) incomplete
// CHECK: ex::returned O(count(v)*unknown(ex::work)) incomplete
// in a sort: for every comparison
// CHECK: ex::sorted O(count(v)*log(count(v))*unknown(ex::work)) incomplete
//
// Another type is made from the element, also for a reference.
// CHECK: ex::converted_to_number O(count(v)) incomplete
// CHECK: ex::converted_to_condition O(count(v)) incomplete
// CHECK: ex::converted_to_sort O(count(v)*log(count(v))) incomplete
// CHECK: ex::converted_from_number O(count(v)) incomplete
// CHECK: ex::converted_text O(count(v)) incomplete
// CHECK: ex::converted_pair O(count(m)) incomplete
//
// controls: nothing is copied, or only something small
// CHECK: ex::by_reference O(count(v)) complete
// CHECK: ex::by_view O(count(v)) complete
// CHECK: ex::by_base O(count(v)) complete
// CHECK: ex::by_pair O(count(m)) complete
// CHECK: ex::by_small_value O(count(v)) complete
// CHECK: ex::by_bit O(count(v)) complete
// CHECK: ex::by_number O(count(v)) complete
// CHECK: ex::other_overload O(count(v)) complete
// CHECK: ex::sorted_small O(count(v)*log(count(v))) complete

#include <algorithm>
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ex {
using Texts = std::vector<std::string>;

void written_out(Texts const &v) {
    auto is_empty = [](std::string s) { return s.empty(); };
    for (auto const &s : v) {
        is_empty(s);
    }
}
auto by_lambda(Texts const &v) {
    return std::count_if(v.begin(), v.end(), [](std::string s) { return s.empty(); });
}
void by_generic_lambda(Texts const &v) {
    std::for_each(v.begin(), v.end(), [](auto s) { s.clear(); });
}
bool by_variable(Texts const &v) {
    auto is_empty = [](std::string s) { return s.empty(); };
    return std::any_of(v.begin(), v.end(), is_empty);
}
bool is_empty(std::string s) { return s.empty(); }
bool by_function(Texts const &v) { return std::any_of(v.begin(), v.end(), is_empty); }
struct IsEmpty {
    bool operator()(std::string s) const { return s.empty(); }
};
bool by_object(Texts const &v) { return std::any_of(v.begin(), v.end(), IsEmpty{}); }
struct IsAnyEmpty {
    template <class T> bool operator()(T s) const { return s.empty(); }
};
bool by_template_object(Texts const &v) { return std::any_of(v.begin(), v.end(), IsAnyEmpty{}); }
void by_rows(std::vector<std::vector<int>> const &v) {
    std::for_each(v.begin(), v.end(), [](std::vector<int> row) { row.pop_back(); });
}
void by_shared(std::vector<std::shared_ptr<int>> const &v) {
    std::for_each(v.begin(), v.end(), [](std::shared_ptr<int> const &p) { *p = 0; });
}

void work();
struct Copied {
    int x = 0;
    Copied() = default;
    Copied(Copied const &other) : x(other.x) { work(); }
};
void copied(std::vector<Copied> const &v) {
    std::for_each(v.begin(), v.end(), [](Copied) {});
}
struct CopiedFromMutable {
    int x = 0;
    CopiedFromMutable() = default;
    CopiedFromMutable(CopiedFromMutable const &) = default;
    CopiedFromMutable(CopiedFromMutable &other) : x(other.x) { work(); }
};
void copied_from_mutable(std::vector<CopiedFromMutable> &v) {
    std::for_each(v.begin(), v.end(), [](CopiedFromMutable) {});
}
struct Destroyed {
    int x = 0;
    ~Destroyed() { work(); }
};
void destroyed(std::vector<Destroyed> const &v) {
    std::for_each(v.begin(), v.end(), [](Destroyed) {});
}
struct Around {
    Copied inside;
};
void copied_member(std::vector<Around> const &v) {
    std::for_each(v.begin(), v.end(), [](Around) {});
}
struct Buffer {
    int *data;
    int size;
    Buffer(Buffer const &other) : data(new int[other.size]), size(other.size) {
        for (int i = 0; i < size; ++i) {
            data[i] = other.data[i];
        }
    }
};
void copied_size(std::vector<Buffer> const &v) {
    std::for_each(v.begin(), v.end(), [](Buffer) {});
}
// the result of the function is destroyed after each call
void returned(std::vector<int> const &v) {
    std::for_each(v.begin(), v.end(), [](int) { return Destroyed{}; });
}
void sorted(std::vector<Copied> &v) {
    std::sort(v.begin(), v.end(), [](Copied a, Copied b) { return a.x < b.x; });
}

struct Number {
    int x = 0;
    Number() = default;
    Number(int n) : x(n) { work(); }
    operator int() const {
        work();
        return x;
    }
};
void converted_to_number(std::vector<Number> const &v) {
    std::for_each(v.begin(), v.end(), [](int) {});
}
auto converted_to_condition(std::vector<Number> const &v) {
    return std::count_if(v.begin(), v.end(), [](int x) { return x > 0; });
}
void converted_to_sort(std::vector<Number> &v) {
    std::sort(v.begin(), v.end(), [](int a, int b) { return a < b; });
}
void converted_from_number(std::vector<int> const &v) {
    std::for_each(v.begin(), v.end(), [](Number const &) {});
}
void converted_text(std::vector<char const *> const &v) {
    std::for_each(v.begin(), v.end(), [](std::string const &) {});
}
// the key is `std::string const`, so this is another type
void converted_pair(std::map<std::string, int> const &m) {
    std::for_each(m.begin(), m.end(), [](std::pair<std::string, int> const &) {});
}

void by_reference(Texts &v) {
    std::for_each(v.begin(), v.end(), [](std::string &s) { s.pop_back(); });
}
void by_view(Texts const &v) {
    std::for_each(v.begin(), v.end(), [](std::string_view) {});
}
struct Derived : Copied {};
void by_base(std::vector<Derived> const &v) {
    std::for_each(v.begin(), v.end(), [](Copied const &) {});
}
void by_pair(std::map<std::string, int> const &m) {
    std::for_each(m.begin(), m.end(), [](auto const &) {});
}
struct Point {
    double x;
    double y;
};
void by_small_value(std::vector<Point> const &v) {
    std::for_each(v.begin(), v.end(), [](Point) {});
}
void by_number(std::vector<int> const &v) {
    std::for_each(v.begin(), v.end(), [](double) {});
}
void by_bit(std::vector<bool> const &v) {
    std::for_each(v.begin(), v.end(), [](bool) {});
}
struct Overloaded {
    void operator()(int) const {}
    void operator()(std::string const &) const {}
};
void other_overload(Texts const &v) { std::for_each(v.begin(), v.end(), Overloaded{}); }
void sorted_small(std::vector<Point> &v) {
    std::sort(v.begin(), v.end(), [](Point a, Point b) { return a.x < b.x; });
}
} // namespace ex
