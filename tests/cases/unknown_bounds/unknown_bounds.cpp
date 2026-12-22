// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What is not known can be filled in with a hint, spelled as the result prints it.
//
// OPTION: bound=unknown(lib::solve)=n^2
// OPTION: bound=unknown(lib::operator==)=1
// CHECK: ex::solve_all O(m*n^2)
// CHECK: ex::through_caller O(k*n^2)
// CHECK: ex::compare O(1)
// a control, which has no hint
// CHECK: ex::prepare O(m*unknown(lib::prepare))

namespace lib {
struct Matrix {};
void solve(Matrix &);
void prepare(Matrix &);
bool operator==(Matrix const &, Matrix const &);
} // namespace lib

namespace ex {
void solve_all(lib::Matrix &matrix, int m) {
    for (int i = 0; i < m; ++i) {
        solve(matrix);
    }
}
void through_caller(lib::Matrix &matrix, int k) { solve_all(matrix, k); }
bool compare(lib::Matrix const &a, lib::Matrix const &b) { return a == b; }
void prepare(lib::Matrix &matrix, int m) {
    for (int i = 0; i < m; ++i) {
        lib::prepare(matrix);
    }
}
} // namespace ex
