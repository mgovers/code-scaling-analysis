// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Gap G6: an inner loop that advances the outer loop's iterator or index continues where the outer one is, so both
// together pass over the data once (power-grid-model: YBusStructure groups the sorted entries by position).
//
// XFAIL: ex::group_by_iterator O(count(elements))
// XFAIL: ex::group_by_index O(n)
// XFAIL: ex::group_by_while O(n)
//
// controls: the inner loop has an index of its own, so it is a product
// CHECK: ex::all_pairs O(n^2)
// CHECK: ex::later_pairs O(n^2)

#include <vector>

namespace ex {
struct Element {
    int pos;
};

int group_by_iterator(std::vector<Element> const &elements) {
    int groups = 0;
    for (auto it = elements.cbegin(); it != elements.cend();) {
        int const pos = it->pos;
        for (; it != elements.cend() && it->pos == pos; ++it) {
        }
        ++groups;
    }
    return groups;
}

int group_by_index(int const *pos, int n) {
    int groups = 0;
    for (int i = 0; i < n;) {
        int const current = pos[i];
        for (; i < n && pos[i] == current; ++i) {
        }
        ++groups;
    }
    return groups;
}

int group_by_while(int const *pos, int n) {
    int groups = 0;
    int i = 0;
    while (i < n) {
        int const current = pos[i];
        while (i < n && pos[i] == current) {
            ++i;
        }
        ++groups;
    }
    return groups;
}

void all_pairs(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
        }
    }
}

void later_pairs(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = i; j < n; ++j) {
        }
    }
}
} // namespace ex
