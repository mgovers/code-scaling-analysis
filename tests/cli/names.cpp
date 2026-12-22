// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Input for the command line test: names that Clang makes up from the place of what they are about.
template <class F> void apply(F f) { f(); }

struct {
    int value;
} unnamed;

template <class T> T copied(T t) { return t; }

void calls() {
    apply([] {});
    copied(unnamed);
}
