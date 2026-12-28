// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The memory of a library that is used as a system library, as with -isystem, but that is not the standard library.
#pragma once
#pragma GCC system_header

#include <cstddef>
#include <cstdlib>

namespace library {
int size = 10;
int total = 0;
void count() {
    for (int i = 0; i < size; ++i) {
        total += i;
    }
}
} // namespace library

void *operator new(std::size_t n) {
    library::count();
    return std::malloc(n);
}
void operator delete(void *p) noexcept {
    library::count();
    std::free(p);
}
