// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A member function of a string goes through the string, through what it is given, or through both. What is written in
// the code does not scale with the input.
//
// A search compares what it looks for at every place, in the worst case ("aaaaab" in "aaaaaaaaaa"):
//
// CHECK: ex::find O(count(p)*count(t)) complete
// CHECK: ex::find_in_view O(count(p)*count(t)) complete
// CHECK: ex::find_pointer O(count(p)*count(t)) complete
// CHECK: ex::find_last O(count(p)*count(t)) complete
// CHECK: ex::find_any_of O(count(p)*count(t)) complete
// CHECK: ex::find_character O(count(t)) complete
// CHECK: ex::find_literal O(count(t)) complete
// CHECK: ex::find_from O(count(p)*count(t)) complete
//
// What comes after the place moves, and what is put there is copied:
//
// CHECK: ex::replace O(count(p) + count(t)) complete
// CHECK: ex::replace_by_characters O(count(t) + n) complete
// CHECK: ex::replace_between O(count(p) + count(t)) complete
// CHECK: ex::replace_by_range O(count(t) + count(v)) complete
// CHECK: ex::replace_by_string_range O(count(p) + count(t)) complete
// CHECK: ex::replace_by_pointers O(count(t) + count(v)) complete
// CHECK: ex::replace_at_by_characters O(count(t) + n) complete
// CHECK: ex::insert_string_range O(count(p) + count(t)) complete
// CHECK: ex::insert_part O(count(p) + count(t)) complete
// CHECK: ex::insert_characters_at O(count(t) + n) complete
// CHECK: ex::insert O(count(p) + count(t)) complete
// CHECK: ex::insert_characters O(count(t) + n) complete
// CHECK: ex::insert_at O(count(t)) complete
// CHECK: ex::compare O(count(p) + count(t)) complete
//
// Only what is added:
//
// CHECK: ex::append O(count(p)) complete
// CHECK: ex::append_characters O(n) complete
// CHECK: ex::append_range O(count(v)) complete
// iterators of a string look like places in the string that they are added to
// CHECK: ex::append_string_range O(count(p)) complete
// CHECK: ex::append_reversed O(count(p)) complete
// CHECK: ex::append_from_local O(count(p)) complete
// CHECK: ex::append_itself O(count(t)) complete
// CHECK: ex::assign_string_range O(count(p)) complete
// CHECK: ex::append_operator O(count(p)) complete
// CHECK: ex::append_character O(1) complete
// CHECK: ex::append_literal O(1) complete
// CHECK: ex::assign O(count(p)) complete
// CHECK: ex::starts O(count(p)) complete
// CHECK: ex::append_default O(1) complete
//
// CHECK: ex::append_all_ranges O(count(words) + total(words)) complete
// CHECK: ex::append_all O(count(words) + total(words)) complete
// one search in t for each word; an empty word is found at once
// CHECK: ex::find_all O(count(t)*total(words) + count(words)) complete
//
// What compares the characters is not from the standard library:
// CHECK: ex::find_ignoring_case O(1) incomplete

#include <string>
#include <string_view>
#include <vector>

namespace ex {
auto find(std::string const &t, std::string const &p) { return t.find(p); }
auto find_in_view(std::string_view t, std::string_view p) { return t.find(p); }
auto find_pointer(std::string const &t, char const *p) { return t.find(p); }
auto find_last(std::string const &t, std::string const &p) { return t.rfind(p); }
auto find_any_of(std::string const &t, std::string const &p) { return t.find_first_of(p); }
auto find_character(std::string const &t) { return t.find('a'); }
auto find_literal(std::string const &t) { return t.find("abc"); }
auto find_from(std::string const &t, std::string const &p, int at) { return t.find(p, at); }

void replace(std::string &t, std::string const &p) { t.replace(0, 1, p); }
void replace_by_characters(std::string &t, int n) { t.replace(0, 1, n, 'x'); }
void replace_between(std::string &t, std::string const &p) { t.replace(t.begin(), t.end(), p); }
void replace_by_range(std::string &t, std::vector<char> const &v) { t.replace(t.begin(), t.end(), v.begin(), v.end()); }
void replace_by_string_range(std::string &t, std::string const &p) {
    t.replace(t.begin(), t.end(), p.begin(), p.end());
}
void replace_by_pointers(std::string &t, std::vector<char> const &v) {
    t.replace(t.begin(), t.begin() + 1, v.data(), v.data() + v.size());
}
void replace_at_by_characters(std::string &t, int n) { t.replace(t.begin(), t.begin() + 1, n, 'x'); }
void insert_string_range(std::string &t, std::string const &p) { t.insert(t.end(), p.begin(), p.end()); }
void insert_part(std::string &t, std::string const &p, int at) { t.insert(0, p, at, 2); }
void insert_characters_at(std::string &t, int n) { t.insert(t.begin(), n, 'x'); }
void insert(std::string &t, std::string const &p) { t.insert(0, p); }
void insert_characters(std::string &t, int n) { t.insert(0, n, 'x'); }
void insert_at(std::string &t) { t.insert(t.begin(), 'x'); }
int compare(std::string const &t, std::string const &p) { return t.compare(p); }

void append(std::string &t, std::string const &p) { t.append(p); }
void append_characters(std::string &t, int n) { t.append(n, 'x'); }
void append_range(std::string &t, std::vector<char> const &v) { t.append(v.begin(), v.end()); }
void append_string_range(std::string &t, std::string &p) { t.append(p.begin(), p.end()); }
void append_reversed(std::string &t, std::string const &p) { t.append(p.rbegin(), p.rend()); }
void append_from_local(std::string &t, std::string const &p) {
    auto const first = p.begin();
    t.append(first + 1, p.end());
}
void append_itself(std::string &t) { t.append(t.begin(), t.end()); }
void assign_string_range(std::string &t, std::string const &p, int at) { t.assign(p.begin() + at, p.end()); }
void append_operator(std::string &t, std::string const &p) { t += p; }
void append_character(std::string &t) { t += 'x'; }
void append_literal(std::string &t) { t += "abc"; }
void assign(std::string &t, std::string const &p) { t.assign(p); }
bool starts(std::string const &t, std::string const &p) { return t.starts_with(p); }

void append_text(std::string &t, std::string const &p = "") { t += p; }
void append_default(std::string &t) {
    append_text(t);
    append_text(t, "abc");
}
void append_all(std::string &t, std::vector<std::string> const &words) {
    for (auto const &word : words) {
        t += word;
    }
}
void append_all_ranges(std::string &t, std::vector<std::string> const &words) {
    for (auto const &word : words) {
        t.append(word.begin(), word.end());
    }
}
int find_all(std::string const &t, std::vector<std::string> const &words) {
    int found = 0;
    for (auto const &word : words) {
        found += t.find(word) != std::string::npos ? 1 : 0;
    }
    return found;
}

struct IgnoringCase : std::char_traits<char> {
    static bool eq(char a, char b);
};
using Text = std::basic_string_view<char, IgnoringCase>;
auto find_ignoring_case(Text t, Text p) { return t.starts_with(p); }
} // namespace ex
