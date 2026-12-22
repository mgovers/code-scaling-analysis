// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Only the loop over the parts turns the size of a part into the total. Any other loop around it repeats the whole
// walk, or one part of it, and multiplies. In every case below the rows have total(...) elements together.
//
// T passes over all rows and all elements, written out, through a call, and in a convergence loop
// CHECK: ex::passes O(T*n + T*total(indptr[...]))
// CHECK: ex::passes_via_call O(T*n + T*total(indptr[...]))
// CHECK: ex::until_converged O(max_iter*n + max_iter*total(indptr[...]))
// CHECK: ex::passes_nested O(T*count(groups) + T*total(groups))
// every row is walked `repeats` times before the next one: again `repeats` times all elements
// CHECK: ex::repeat_each_row O(count(groups)*repeats + repeats*total(groups))
// CHECK: ex::repeat_each_row_via_call O(count(groups)*repeats + repeats*total(groups))
//
// for every element of a row, that row once more: the sum of the squared lengths, at most the longest row times all
// elements. The second walk is in a call, in a lambda, or both are in the call.
// CHECK: ex::row_per_element O(count(groups) + max(groups)*total(groups))
// CHECK: ex::row_per_element_lambda O(max(indptr[...])*total(indptr[...]) + n)
// CHECK: ex::pairs_per_row O(count(groups) + max(groups)*total(groups))
// sorting each row: at most all elements times the logarithm of the longest row
// CHECK: ex::sort_rows O(count(groups) + log(max(groups))*total(groups))
// CHECK: ex::sort_rows_inline O(count(groups) + log(max(groups))*total(groups))
//
// controls: three levels of parts. Every row is in one plane and every element in one row, so nothing is repeated;
// `total(plane)` is the number of elements of all planes, called `total(planes[...])` outside of the loop over them.
//
// CHECK: ex::planes_once O(count(planes) + total(plane) + total(planes))
// CHECK: ex::planes_via_call O(count(planes) + total(plane) + total(planes))
//
// a loop around it repeats everything
//
// CHECK: ex::planes_repeated O(T*count(planes) + T*total(planes[...]) + T*total(planes))
//
// a loop that visits more than its own part (n entries besides those of row i) can visit the same entries for every
// row, and so repeats what is inside: at most all of `b`, for each of the n rows
// CHECK: ex::more_than_a_part O(n*total(b[...]) + n^2 + total(a[...]))

#include <algorithm>
#include <vector>

namespace ex {
using Row = std::vector<int>;
using Rows = std::vector<Row>;

long passes(int const *indptr, int const *data, int n, int T) {
    long sum = 0;
    for (int t = 0; t < T; ++t) {
        for (int row = 0; row < n; ++row) {
            for (int k = indptr[row]; k < indptr[row + 1]; ++k) {
                sum += data[k];
            }
        }
    }
    return sum;
}

long one_pass(int const *row_start, int const *data, int n_rows) {
    long sum = 0;
    for (int row = 0; row < n_rows; ++row) {
        for (int k = row_start[row]; k < row_start[row + 1]; ++k) {
            sum += data[k];
        }
    }
    return sum;
}
long passes_via_call(int const *indptr, int const *data, int n, int T) {
    long sum = 0;
    for (int t = 0; t < T; ++t) {
        sum += one_pass(indptr, data, n);
    }
    return sum;
}

void until_converged(int const *indptr, int const *data, int n, int max_iter) {
    int iteration = 0;
    double error = 1.0;
    while (error > 1e-8) {
        if (iteration++ == max_iter) {
            return;
        }
        error /= static_cast<double>(one_pass(indptr, data, n));
    }
}

long passes_nested(Rows const &groups, int T) {
    long sum = 0;
    for (int t = 0; t < T; ++t) {
        for (auto const &group : groups) {
            for (int x : group) {
                sum += x;
            }
        }
    }
    return sum;
}

long repeat_each_row(Rows const &groups, int repeats) {
    long sum = 0;
    for (auto const &group : groups) {
        for (int r = 0; r < repeats; ++r) {
            for (int x : group) {
                sum += x;
            }
        }
    }
    return sum;
}

long sum_row(Row const &row) {
    long sum = 0;
    for (int x : row) {
        sum += x;
    }
    return sum;
}
long repeat_each_row_via_call(Rows const &groups, int repeats) {
    long sum = 0;
    for (auto const &group : groups) {
        for (int r = 0; r < repeats; ++r) {
            sum += sum_row(group);
        }
    }
    return sum;
}

long row_per_element(Rows const &groups) {
    long sum = 0;
    for (auto const &group : groups) {
        for (int x : group) {
            sum += x * sum_row(group);
        }
    }
    return sum;
}

long row_per_element_lambda(int const *indptr, int n) {
    long sum = 0;
    for (int row = 0; row < n; ++row) {
        auto const walk = [&] {
            for (int k = indptr[row]; k < indptr[row + 1]; ++k) {
                ++sum;
            }
        };
        walk(); // also on its own: this must not decide what the call below costs
        for (int k = indptr[row]; k < indptr[row + 1]; ++k) {
            walk();
        }
    }
    return sum;
}

long pairs(Row const &row) {
    long sum = 0;
    for (int a : row) {
        for (int b : row) {
            sum += a * b;
        }
    }
    return sum;
}
long pairs_per_row(Rows const &groups) {
    long sum = 0;
    for (auto const &group : groups) {
        sum += pairs(group);
    }
    return sum;
}

void more_than_a_part(int const *a, int const *b, int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n + a[i]; ++j) {
            for (int k = b[j]; k < b[j + 1]; ++k) {
            }
        }
    }
}

void sort_row(Row &row) { std::sort(row.begin(), row.end()); }
void sort_rows(Rows &groups) {
    for (auto &group : groups) {
        sort_row(group);
    }
}

void sort_rows_inline(Rows &groups) {
    for (auto &group : groups) {
        std::sort(group.begin(), group.end());
    }
}

long planes_once(std::vector<Rows> const &planes) {
    long sum = 0;
    for (auto const &plane : planes) {
        for (auto const &row : plane) {
            for (int x : row) {
                sum += x;
            }
        }
    }
    return sum;
}

long sum_rows(Rows const &rows) {
    long sum = 0;
    for (auto const &row : rows) {
        for (int x : row) {
            sum += x;
        }
    }
    return sum;
}
long planes_via_call(std::vector<Rows> const &planes) {
    long sum = 0;
    for (auto const &plane : planes) {
        sum += sum_rows(plane);
    }
    return sum;
}

long planes_repeated(std::vector<Rows> const &planes, int T) {
    long sum = 0;
    for (int t = 0; t < T; ++t) {
        sum += planes_via_call(planes);
    }
    return sum;
}
} // namespace ex
