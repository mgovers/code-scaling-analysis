// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The bound of the inner loop is computed from the counter of the outer one. That is not a partition: the rows of a
// triangle add up to n * (n - 1) / 2, or n * (n + 1) / 2 with the diagonal.
//
// CHECK: ex::below O(n^2) complete
// CHECK: ex::below_or_equal O(n^2) complete
// CHECK: ex::from_diagonal O(n^2) complete
// CHECK: ex::after_diagonal O(n^2) complete
// CHECK: ex::half_of_row O(n^2) complete
// the sum of k over all k < j < i is of the order n^3, and so is that of i^2
// CHECK: ex::tetrahedron O(n^3) complete
// CHECK: ex::square_of_counter O(n^3) complete
//
// Counting down from n, the counter is at most n, but how often that loop runs is a known gap (see counting_down).
//
// XFAIL: ex::counts_down O(n^2)
// CHECK: ex::counts_down O(iter@N*n) incomplete
// XFAIL: ex::inner_counts_down O(n^2)
//
// The triangle in each row, from 0 to its length: at most the longest row for every element
//
// CHECK: ex::pairs_in_row O(count(rows) + max(rows[...])*total(rows[...])) complete
//
// Where a row ends is not its length, but the number of elements before it: the largest of those for every element
//
// CHECK: ex::up_to_position O(n + ptr[...]*total(ptr[...])) complete
//
// What is below zero counts too: i goes from -m to n, and -i is at most m
//
// CHECK: ex::below_zero O(m*n + m^2) complete
//
// The counter can get far above n where the inner loop is: by a step of any size, by a loop, or because the bound is
// only checked after it. Nothing says how far, so the size is not known.
//
// CHECK: ex::large_step O(iter@N*n) incomplete
// CHECK: ex::moved_in_body O(iter@N*n + m*n) incomplete
// CHECK: ex::checked_late O(iter@N*n) incomplete
// nor is what a function makes of the counter
// CHECK: ex::by_function O(iter@N*n) incomplete
// nor how large a number of a view is, or the position that it gives
// CHECK: ex::over_view O(count(views::iota(...))*iter@N) incomplete
// CHECK: ex::over_positions O(count(views::enumerate(...))*iter@N) incomplete
//
// The smallest of two numbers is at most the one that is known. The blocks add up to n: this is too high, but not low.
//
// XFAIL: ex::blocks O(n)
// CHECK: ex::blocks O(n^2) complete
//
// controls: a constant triangle, and an inner loop to a constant
//
// CHECK: ex::constant O(1) complete
// CHECK: ex::at_most_constant O(n) complete

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <vector>

namespace ex {
void below(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < i; ++j) {
        }
    }
}
void below_or_equal(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j <= i; ++j) {
        }
    }
}
void from_diagonal(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = i; j < n; ++j) {
        }
    }
}
void after_diagonal(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
        }
    }
}
void half_of_row(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < i / 2; ++j) {
        }
    }
}
void tetrahedron(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < i; ++j) {
            for (int k = 0; k < j; ++k) {
            }
        }
    }
}
void square_of_counter(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < i * i; ++j) {
        }
    }
}

void counts_down(int n) {
    for (int i = n; i > 0; --i) {
        for (int j = 0; j < i; ++j) {
        }
    }
}
void inner_counts_down(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = i; j > 0; --j) {
        }
    }
}

void pairs_in_row(std::vector<std::vector<int>> const &rows) {
    for (std::size_t i = 0; i < rows.size(); ++i) {
        for (std::size_t j = 0; j < rows[i].size(); ++j) {
            for (std::size_t k = 0; k < j; ++k) {
            }
        }
    }
}
void up_to_position(int const *ptr, int n) {
    for (int i = 0; i < n; ++i) {
        for (int k = ptr[i]; k < ptr[i + 1]; ++k) {
            for (int j = 0; j < k; ++j) {
            }
        }
    }
}
void below_zero(int m, int n) {
    for (int i = -m; i < n; ++i) {
        for (int j = 0; j < -i; ++j) {
        }
    }
}

void large_step(int n, int step) {
    for (int i = 0; i < n;) {
        i += step;
        for (int j = 0; j < i; ++j) {
        }
    }
}
void moved_in_body(int n, int m) {
    for (int i = 0; i < n; ++i) {
        for (int t = 0; t < m; ++t) {
            ++i;
        }
        for (int j = 0; j < i; ++j) {
        }
    }
}
void checked_late(int n, int m) {
    for (int i = m;; ++i) {
        for (int j = 0; j < i; ++j) {
        }
        if (i >= n) {
            break;
        }
    }
}
int square(int i) { return i * i; }
void by_function(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < square(i); ++j) {
        }
    }
}
void over_view(int n) {
    for (int i : std::views::iota(0, n)) {
        for (int j = 0; j < i; ++j) {
        }
    }
}
void over_positions(std::vector<int> const &v) {
    for (auto [i, x] : std::views::enumerate(v)) {
        for (int j = 0; j < i; ++j) {
        }
    }
}

void blocks(int n, int size) {
    for (int i = 0; i < n; i += size) {
        for (int j = i; j < std::min(i + size, n); ++j) {
        }
    }
}

void constant() {
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < i; ++j) {
        }
    }
}
void at_most_constant(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < std::min(i, 8); ++j) {
        }
    }
}
} // namespace ex
