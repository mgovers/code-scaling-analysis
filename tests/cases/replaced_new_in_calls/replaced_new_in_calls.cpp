// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The program has its own `operator new`, which goes through the first `size` elements of a table. This case is on its
// own, because that changes every allocation in the file. `std::make_unique` gets memory for one number, so it runs
// that once.
//
// XFAIL: ex::makes O(size)
//
// controls: how that cost is named in an ordinary call, and taking over a pointer, which needs no memory
//
// CHECK: ex::ordinary O(size) complete
// CHECK: ex::takes O(1) complete

#include <cstddef>
#include <cstdlib>
#include <memory>

int table[1000];
int size = 0;
int total() {
    int sum = 0;
    for (int i = 0; i < size; ++i) {
        sum += table[i];
    }
    return sum;
}
void *operator new(std::size_t n) { return std::malloc(n + static_cast<std::size_t>(total())); }
void operator delete(void *p) noexcept { std::free(p); }

namespace ex {
std::unique_ptr<int> makes() { return std::make_unique<int>(3); }
void *ordinary() { return ::operator new(sizeof(int)); }
std::unique_ptr<int> takes(int *p) { return std::unique_ptr<int>{p}; }
} // namespace ex
