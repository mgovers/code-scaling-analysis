// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The iterators of libstdc++ are other classes in its debug mode. A `const_iterator` is still at the same place as the
// `iterator` that it is made from, so all of the container is walked. What the debug mode does is not counted.
//
// CHECK: ex::whole O(count(values)) incomplete

#define _GLIBCXX_DEBUG // this is how it is switched on

#include <algorithm>
#include <vector>

namespace ex {

void walk(std::vector<int>::const_iterator begin, std::vector<int>::const_iterator end) {
    std::for_each(begin, end, [](int) {});
}
void whole(std::vector<int> &values) { walk(values.begin(), values.end()); }

} // namespace ex
