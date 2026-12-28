// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Input for the command line test: names that Clang makes up from the place of what they are about.
template <class F> void apply(F f) { f(); }

struct {
    int value;
} unnamed;

template <class T> T copied(T t) { return t; }

namespace {
template <class T> struct Box {
    ~Box() { value = 0; }
    int get(int, char const *, ...) const & { return 1; }
    int get() & { return 2; }
    template <class U> operator U *() { return nullptr; }
    operator T() const { return value; }
    template <class U> bool operator<<(U) { return true; }
    T value{};
};
template <unsigned N> struct Text {
    char text[N];
    constexpr Text(char const (&from)[N]) {
        for (unsigned i = 0; i < N; ++i)
            text[i] = from[i];
    }
};
template <Text T> int titled(int n) { return n; }
} // namespace

void calls() {
    apply([] {});
    copied(unnamed);
    Box<int> box;
    int *pointer = box;
    box << 1L;
    int const number = box;
    titled<"a<b">(number + box.get(1, "") + box.get());
}

// no instance, so the names as written are reported
namespace {
template <class T> struct NeverUsed {
    ~NeverUsed() {}
    operator T() const { return T{}; }
};
} // namespace
