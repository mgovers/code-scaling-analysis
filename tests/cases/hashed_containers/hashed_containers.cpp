// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// One key in a hash table: finding, adding and removing it is constant on average, whatever the size of the table.
//
// CHECK: ex::set_find O(1) complete
// CHECK: ex::map_reads O(1) complete
// CHECK: ex::adds O(1) complete
// CHECK: ex::removes O(1) complete
// CHECK: ex::makes_group O(1) complete
// CHECK: ex::multi_find O(1) complete
//
// once per key, in a table and in a tree next to each other: the same code costs a logarithm more in the tree
//
// CHECK: ex::counts_words O(count(keys)) complete
// CHECK: ex::counts_in_tree O(count(keys)*log(count(seen))) complete
//
// Several elements can have the same key: all of those are counted, returned or removed one by one. The tool names
// their number after the function that finds them. To remove the one that an iterator is at, the table walks to the one
// before it, which can be past all that are equal.
//
// CHECK: ex::multi_count O(count(s.equal_range(...))) complete
// CHECK: ex::multi_range O(count(m.equal_range(...))) complete
// CHECK: ex::multi_erase O(count(m.equal_range(...))) complete
// CHECK: ex::multi_erase_at O(count(s.equal_range(...))) complete
//
// also in terms of the caller
//
// CHECK: ex::calls_count O(count(mine.equal_range(...))) complete

#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ex {
using Counts = std::unordered_map<int, int>;
using Bag = std::unordered_multiset<int>;
using Pairs = std::unordered_multimap<int, int>;

bool set_find(std::unordered_set<int> const &s, int x) { return s.find(x) != s.end() && s.contains(x); }
int map_reads(Counts const &m, int x) { return m.at(x) + static_cast<int>(m.count(x)); }
void adds(Counts &m, int x) {
    m[x] = 1;
    m.insert({x, 1});
    m.emplace(x, 1);
    m.try_emplace(x, 1);
    m.insert_or_assign(x, 1);
}
void removes(Counts &m, int x) {
    m.erase(x);
    m.erase(m.begin());
}
void makes_group(std::unordered_map<int, std::vector<int>> &groups, int x) { groups[x].push_back(x); }
bool multi_find(Bag const &s, int x) { return s.find(x) != s.end(); }

void counts_words(Counts &seen, std::vector<int> const &keys) {
    for (int const key : keys) {
        ++seen[key];
    }
}
void counts_in_tree(std::set<int> &seen, std::vector<int> const &keys) {
    for (int const key : keys) {
        seen.insert(key);
    }
}

int multi_count(Bag const &s, int x) { return static_cast<int>(s.count(x)); }
int multi_range(Pairs const &m, int x) { return m.equal_range(x).first->second; }
void multi_erase(Pairs &m, int x) { m.erase(x); }
void multi_erase_at(Bag &s, Bag::const_iterator place) { s.erase(place); }
int calls_count(Bag const &mine) { return multi_count(mine, 1); }
} // namespace ex
