// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Local variables that each use the previous one many times. Working out all of these uses one by one takes 8^11 steps
// for the first function, so this test case does not finish if that is what happens.
//
// Every v is a multiple of -a.
//
// CHECK: ex::sums O(a + n)
// CHECK: ex::call_sums O(x + y)
//
// Every v is a multiple of a - b, so its negative is at most a multiple of b.
//
// CHECK: ex::negated_sums O(b)
// CHECK: ex::call_negated_sums O(y)
//
// v3 is (a + b)^8 for the caller. A power that is too long to write out gets a name, which claims nothing.
//
// CHECK: ex::squares O(v3)
// CHECK: ex::call_squares O((x + y)^8)
// CHECK: ex::powers O(v4)
// CHECK: ex::call_powers O(powers::v3^8)
//
// Both v and w are used by both of the next ones, which is 2^20 ways to get from the last to the first.
//
// CHECK: ex::crossed O(a + b + n)
//
// The same in one expression: whether a product is negative depends on both of its sides, at every level.
// Dividing by -2 swaps the sides of a - b, 30 times.
//
// CHECK: ex::one_product O(a^30)
// CHECK: ex::one_difference O(a)

namespace ex {
void sums(int n, int a) {
    int const v0 = -a;
    int const v1 = v0 + v0 + v0 + v0 + v0 + v0 + v0 + v0;
    int const v2 = v1 + v1 + v1 + v1 + v1 + v1 + v1 + v1;
    int const v3 = v2 + v2 + v2 + v2 + v2 + v2 + v2 + v2;
    int const v4 = v3 + v3 + v3 + v3 + v3 + v3 + v3 + v3;
    int const v5 = v4 + v4 + v4 + v4 + v4 + v4 + v4 + v4;
    int const v6 = v5 + v5 + v5 + v5 + v5 + v5 + v5 + v5;
    int const v7 = v6 + v6 + v6 + v6 + v6 + v6 + v6 + v6;
    int const v8 = v7 + v7 + v7 + v7 + v7 + v7 + v7 + v7;
    int const v9 = v8 + v8 + v8 + v8 + v8 + v8 + v8 + v8;
    int const v10 = v9 + v9 + v9 + v9 + v9 + v9 + v9 + v9;
    int const v11 = v10 + v10 + v10 + v10 + v10 + v10 + v10 + v10;
    for (int i = 0; i < n - v11; ++i) {
    }
}
void call_sums(int x, int y) { sums(x, y); }

void negated_sums(int a, int b) {
    int const v0 = a - b;
    int const v1 = v0 + v0 + v0 + v0 + v0 + v0 + v0 + v0;
    int const v2 = v1 + v1 + v1 + v1 + v1 + v1 + v1 + v1;
    int const v3 = v2 + v2 + v2 + v2 + v2 + v2 + v2 + v2;
    int const v4 = v3 + v3 + v3 + v3 + v3 + v3 + v3 + v3;
    int const v5 = v4 + v4 + v4 + v4 + v4 + v4 + v4 + v4;
    int const v6 = v5 + v5 + v5 + v5 + v5 + v5 + v5 + v5;
    int const v7 = v6 + v6 + v6 + v6 + v6 + v6 + v6 + v6;
    for (int i = 0; i < -v7; ++i) {
    }
}
void call_negated_sums(int x, int y) { negated_sums(x, y); }

void squares(int a, int b) {
    int const v0 = a + b;
    int const v1 = v0 * v0;
    int const v2 = v1 * v1;
    int const v3 = v2 * v2;
    for (int i = 0; i < v3; ++i) {
    }
}
void call_squares(int x, int y) { squares(x, y); }

void powers(int a, int b, int c) {
    int const v0 = a + b + c;
    int const v1 = v0 * v0 * v0 * v0 * v0 * v0 * v0 * v0;
    int const v2 = v1 * v1 * v1 * v1 * v1 * v1 * v1 * v1;
    int const v3 = v2 * v2 * v2 * v2 * v2 * v2 * v2 * v2;
    int const v4 = v3 * v3 * v3 * v3 * v3 * v3 * v3 * v3;
    for (int i = 0; i < v4; ++i) {
    }
}
void call_powers(int x, int y, int z) { powers(x, y, z); }

void crossed(int n, int a, int b) {
    int const v0 = -a;
    int const w0 = -b;
    int const v1 = v0 + w0;
    int const w1 = w0 + v0;
    int const v2 = v1 + w1;
    int const w2 = w1 + v1;
    int const v3 = v2 + w2;
    int const w3 = w2 + v2;
    int const v4 = v3 + w3;
    int const w4 = w3 + v3;
    int const v5 = v4 + w4;
    int const w5 = w4 + v4;
    int const v6 = v5 + w5;
    int const w6 = w5 + v5;
    int const v7 = v6 + w6;
    int const w7 = w6 + v6;
    int const v8 = v7 + w7;
    int const w8 = w7 + v7;
    int const v9 = v8 + w8;
    int const w9 = w8 + v8;
    int const v10 = v9 + w9;
    int const w10 = w9 + v9;
    int const v11 = v10 + w10;
    int const w11 = w10 + v10;
    int const v12 = v11 + w11;
    int const w12 = w11 + v11;
    int const v13 = v12 + w12;
    int const w13 = w12 + v12;
    int const v14 = v13 + w13;
    int const w14 = w13 + v13;
    int const v15 = v14 + w14;
    int const w15 = w14 + v14;
    int const v16 = v15 + w15;
    int const w16 = w15 + v15;
    int const v17 = v16 + w16;
    int const w17 = w16 + v16;
    int const v18 = v17 + w17;
    int const w18 = w17 + v17;
    int const v19 = v18 + w18;
    int const w19 = w18 + v18;
    int const v20 = v19 + w19;
    int const w20 = w19 + v19;
    for (int i = 0; i < n - v20; ++i) {
    }
}

void one_product(int a) {
    for (int i = 0;
         i < (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) *
                 (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) *
                 (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3) * (a - 3);
         ++i) {
    }
}
void one_difference(int a, int b) {
    for (int i = 0;
         i <
         ((((((((((((((((((((((((((((((a - b) / -2) / -2) / -2) / -2) / -2) / -2) / -2) / -2) / -2) / -2) / -2) / -2) /
                          -2) /
                         -2) /
                        -2) /
                       -2) /
                      -2) /
                     -2) /
                    -2) /
                   -2) /
                  -2) /
                 -2) /
                -2) /
               -2) /
              -2) /
             -2) /
            -2) /
           -2) /
          -2) /
             -2;
         ++i) {
    }
}
} // namespace ex
