// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Two members of class templates in the same place of the code, because of a macro, with the same
// name or nearly so. Only the first of each two is used, and is constant. The second is another function: it goes over
// `v` once, and has to stay, because no instance shows it.
//
// CHECK: ex::Repeated::Inner<type-parameter-1-0, 0>::run absent
// CHECK: ex::Repeated<int>::Inner<int, 0>::run O(1) complete
// CHECK: ex::Repeated::Inner<type-parameter-1-0, 1>::run O(count(v)) incomplete
//
// the expectation holds for all functions of that name, so not for the first one if it is there as well
// CHECK: ex::Blocks::run(std::vector<T> &)::Local::visit O(count(v)) incomplete
// CHECK: ex::Blocks<int>::run(std::vector<int> &)::Local::visit O(1) complete

#include <vector>

namespace ex {
struct Constant {
    static void go(std::vector<int> &) {}
};
struct Linear {
    static void go(std::vector<int> &v) {
        for (int &e : v) {
            e = 0;
        }
    }
};

template <int kind> struct Step : Constant {};
template <> struct Step<1> : Linear {};
#define INNER(KIND)                                                                                                    \
    template <class U> struct Inner<U, KIND> {                                                                         \
        void run(std::vector<int> &v) { Step<KIND>::go(v); }                                                           \
    };
#define ALL_KINDS(MACRO) MACRO(0) MACRO(1)
template <class T> struct Repeated {
    template <class U, int kind> struct Inner {};
    ALL_KINDS(INNER)
};

#define LOCAL(WORK)                                                                                                    \
    {                                                                                                                  \
        struct Local {                                                                                                 \
            void visit(std::vector<T> &v) { WORK::go(v); }                                                             \
        };                                                                                                             \
        Local{}.visit(v);                                                                                              \
    }
#define BLOCKS                                                                                                         \
    if constexpr (sizeof(T) == sizeof(int))                                                                            \
    LOCAL(Constant) else LOCAL(Linear)
template <class T> struct Blocks {
    void run(std::vector<T> &v) { BLOCKS }
};

void use(std::vector<int> &v) {
    Repeated<int>::Inner<int, 0>{}.run(v);
    Blocks<int>{}.run(v);
}
} // namespace ex
