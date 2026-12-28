// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A member of a class template is reported through its instances (`ex::Solver<int>::call`), and not as it is written as
// well (`ex::Solver::call`): what the latter calls can depend on the type. Each loop below visits every element of `v`
// once. An expectation holds for all overloads of that name, so one that has to stay and one that has to go differ in
// cost.
//
// CHECK: ex::Solver::call absent
// CHECK: ex::Solver::work absent
// CHECK: ex::Solver<int>::call O(count(v)) complete
//
// a member template, a member of a nested class and of a local one, and a friend
// CHECK: ex::Kinds::converted absent
// CHECK: ex::Kinds<int>::converted<long> O(count(v)) complete
// CHECK: ex::Kinds::Inner::nested absent
// CHECK: ex::Kinds<int>::Inner::nested O(count(v)) complete
// CHECK: ex::Kinds::with_local(std::vector<T> &)::Local::visit absent
// CHECK: ex::Kinds<int>::with_local(std::vector<int> &)::Local::visit O(count(v)) complete
// CHECK: ex::befriended O(count(v)) complete
//
// members that are defined outside their class
// CHECK: ex::Outside::sum absent
// CHECK: ex::Outside<int>::sum O(count(v)) complete
// CHECK: ex::Outside::converted absent
// CHECK: ex::Outside<int>::converted<long> O(count(v)) complete
//
// a partial specialization that is used, while the general form is not
// CHECK: ex::Partial<type-parameter-0-0 *>::work absent
// CHECK: ex::Partial<int *>::work O(count(v)) complete
// CHECK: ex::Partial::work O(1) incomplete
//
// An instance can lack a part of the code, so these templates stay. A lookup that is constant in a dense matrix and
// goes over `v` in a sparse one, of which both are used or only the first, a branch that no type can take, and an `if
// constexpr` in lambdas: a generic one, one in a template argument, and one that initializes a member.
//
// CHECK: ex::BothUsed::lookup O(count(v)) incomplete
// CHECK: ex::BothUsed<ex::Dense>::lookup O(1) complete
// CHECK: ex::BothUsed<ex::Sparse>::lookup O(count(v)) complete
// CHECK: ex::DenseUsed::lookup O(count(v)) incomplete
// CHECK: ex::DenseUsed<ex::Dense>::lookup O(1) complete
// CHECK: ex::NeverTaken::lookup O(count(v)) incomplete
// CHECK: ex::NeverTaken<ex::Dense>::lookup O(1) complete
// CHECK: ex::InLambda::lookup O(count(keys)*count(v)) incomplete
// CHECK: ex::InLambda<ex::Dense>::lookup O(count(keys)) complete
// CHECK: ex::InArgument::lookup O(unknown(ex::apply::f)) incomplete
// CHECK: ex::InArgument<ex::Dense>::lookup O(1) complete
// CHECK: ex::InMember::InMember<Storage> O(1) incomplete
// CHECK: ex::InUnion::InUnion<Storage> O(1) incomplete
// CHECK: ex::DefinedOutside::lookup O(count(v)) incomplete
// CHECK: ex::DefinedOutside<ex::Dense>::lookup O(1) complete
//
// The same for what is done for each element of a pack. It is empty in all but the last, where `+` needs two elements.
// What this `+` does is not known in the template, and there is none in the instance.
//
// CHECK: ex::EmptyPack::lookup O(count(v)) incomplete
// CHECK: ex::EmptyPack<>::lookup O(1) complete
// CHECK: ex::EmptyBases::EmptyBases<Bases...> O(1) incomplete
// CHECK: ex::ImplicitBases::ImplicitBases<Bases...> O(1) incomplete
// CHECK: ex::ImplicitBases::~ImplicitBases<Bases...> O(1) incomplete
// CHECK: ex::LocalBases::run O(1) incomplete
// CHECK: ex::AsArgument::size O(1) incomplete
// CHECK: ex::InType::lookup O(count(v)) incomplete
// CHECK: ex::InType<>::lookup O(count(v)) complete
// CHECK: ex::OneElement::sum O(1) incomplete
// CHECK: ex::OneElement<int>::sum O(1) complete
//
// controls for that: an ordinary `if`, a lambda without such code, and a pack of which only the size is used
// CHECK: ex::OrdinaryIf::lookup absent
// CHECK: ex::OrdinaryIf<ex::Dense>::lookup O(count(v)) complete
// CHECK: ex::PlainLambda::lookup absent
// CHECK: ex::PlainLambda<int>::lookup O(count(keys)) complete
// CHECK: ex::OnlySize::size absent
// CHECK: ex::OnlySize<int>::size O(1) complete
//
// the same as overloads: these are two functions, of which only one is used
// CHECK: ex::LookupOverloads::lookup O(count(v)) incomplete
// CHECK: ex::LookupOverloads<ex::Dense>::lookup O(1) complete
//
// controls: what has no instance stays. A class that is never used, and a member that is not used of a class that is:
// CHECK: ex::Unused::work O(count(v)) incomplete
// CHECK: ex::PartlyUsed::used absent
// CHECK: ex::PartlyUsed::unused O(count(v)) incomplete
//
// the overload that is not used has the loop, the other one is constant. In the second class only `requires` differs.
// CHECK: ex::Overloads::work O(count(v)) incomplete
// CHECK: ex::Overloads<int>::work O(1) complete
// CHECK: ex::Constrained::work O(count(v)) incomplete
// CHECK: ex::Constrained<int>::work O(1) complete
//
// only a specialization is used, of the class or of the member: its code is another one, without the loop
// CHECK: ex::Specialized::work O(count(v)) incomplete
// CHECK: ex::Specialized<int>::work O(1) complete
// CHECK: ex::SpecializedMember::work O(count(v)) incomplete
// CHECK: ex::SpecializedMember<int>::work O(1) complete

#include <algorithm>
#include <type_traits>
#include <vector>

namespace ex {
template <class T> struct Solver {
    void work(int) {}
    void work(std::vector<T> &v) {
        for (T &e : v) {
            e = 0;
        }
    }
    void call(std::vector<T> &v) { work(v); }
    void call_other() { work(1); }
};

template <class T> struct Kinds {
    template <class U> void converted(std::vector<T> &v, U value) {
        for (T &e : v) {
            e = static_cast<T>(value);
        }
    }
    struct Inner {
        void nested(std::vector<T> &v) {
            for (T &e : v) {
                e = 0;
            }
        }
    };
    void with_local(std::vector<T> &values) {
        struct Local {
            void visit(std::vector<T> &v) {
                for (T &e : v) {
                    e = 0;
                }
            }
        };
        Local{}.visit(values);
    }
    friend void befriended(Kinds const &, std::vector<T> &v) {
        for (T &e : v) {
            e = 0;
        }
    }
};

template <class T> struct Outside {
    void sum(std::vector<T> &v);
    template <class U> void converted(std::vector<T> &v, U value);
};
template <class T> void Outside<T>::sum(std::vector<T> &v) {
    for (T &e : v) {
        e = 0;
    }
}
template <class T> template <class U> void Outside<T>::converted(std::vector<T> &v, U value) {
    for (T &e : v) {
        e = static_cast<T>(value);
    }
}

template <class T> struct Partial {
    void work(std::vector<int> &) {}
};
template <class T> struct Partial<T *> {
    void work(std::vector<int> &v) {
        for (int &e : v) {
            e = 0;
        }
    }
};

template <class T> struct Unused {
    void work(std::vector<T> &v) {
        for (T &e : v) {
            e = 0;
        }
    }
};

template <class T> struct PartlyUsed {
    void used() {}
    void unused(std::vector<T> &v) {
        for (T &e : v) {
            e = 0;
        }
    }
};

template <class T> struct Overloads {
    void work(int) {}
    void work(std::vector<T> &v) {
        for (T &e : v) {
            e = 0;
        }
    }
};

template <class T> struct Constrained {
    void work(std::vector<T> &)
        requires(sizeof(T) > 1)
    {}
    void work(std::vector<T> &v)
        requires(sizeof(T) == 1)
    {
        for (T &e : v) {
            e = 0;
        }
    }
};

template <class T> struct Specialized {
    void work(std::vector<T> &v) {
        for (T &e : v) {
            e = 0;
        }
    }
};
template <> struct Specialized<int> {
    void work(std::vector<int> &) {}
};

template <class T> struct SpecializedMember {
    void work(std::vector<T> &v) {
        for (T &e : v) {
            e = 0;
        }
    }
};
template <> void SpecializedMember<int>::work(std::vector<int> &) {}

struct Dense {};
struct Sparse {};
template <class Storage> constexpr bool is_dense = false;
template <> constexpr bool is_dense<Dense> = true;

template <class Storage> struct BothUsed {
    int lookup(std::vector<int> const &v, int key) {
        if constexpr (is_dense<Storage>) {
            return key;
        } else {
            for (int e : v) {
                if (e == key) {
                    return e;
                }
            }
            return 0;
        }
    }
};
template <class Storage> struct DenseUsed {
    int lookup(std::vector<int> const &v, int key) {
        if constexpr (is_dense<Storage>) {
            return key;
        } else {
            for (int e : v) {
                if (e == key) {
                    return e;
                }
            }
            return 0;
        }
    }
};
template <class Storage> struct InLambda {
    std::vector<Storage> keys;
    int lookup(std::vector<int> const &v) {
        int found = 0;
        std::for_each(keys.begin(), keys.end(), [&](auto const &key) {
            if constexpr (is_dense<std::remove_cvref_t<decltype(key)>>) {
                ++found;
            } else {
                for (int e : v) {
                    found += e;
                }
            }
        });
        return found;
    }
};
inline int sum(std::vector<int> const &v) {
    int result = 0;
    for (int e : v) {
        result += e;
    }
    return result;
}
template <class... Keys> struct EmptyPack {
    int lookup(std::vector<int> const &v) { return (0 + ... + (sum(v) + static_cast<int>(sizeof(Keys)))); }
};
template <class... Bases> struct EmptyBases : Bases... {
    EmptyBases() : Bases()... {}
};
template <class... Bases> struct ImplicitBases : Bases... {
    ImplicitBases() {}
    ~ImplicitBases() {}
};
template <class... Bases> struct LocalBases {
    void run() {
        struct All : Bases... {};
        All all;
    }
};
template <class... Keys> struct InType {
    int lookup(std::vector<int> const &v) {
        int (*callback)(Keys...) = nullptr;
        return sum(v);
    }
};
template <template <class> class... Keys> int size_of() { return 0; }
template <template <class> class... Keys> struct AsArgument {
    int size() { return size_of<Keys...>(); }
};
template <class... Keys> struct OneElement {
    int sum(Keys const &...keys) { return (keys + ...); }
};
template <auto f> int apply(std::vector<int> const &v) { return f(v); }
template <class Storage> struct InArgument {
    int lookup(std::vector<int> const &v) {
        return apply<[](std::vector<int> const &w) {
            if constexpr (is_dense<Storage>) {
                return 0;
            } else {
                return sum(w);
            }
        }>(v);
    }
};
template <class Storage> struct InMember {
    int start = [] {
        if constexpr (is_dense<Storage>) {
            return 0;
        } else {
            return 1;
        }
    }();
    InMember() {}
};
template <class Storage> struct InUnion {
    union {
        int start = [] {
            if constexpr (is_dense<Storage>) {
                return 0;
            } else {
                return 1;
            }
        }();
        long other;
    };
    InUnion() {}
};
template <class Storage> struct DefinedOutside {
    int lookup(std::vector<int> const &v);
};
template <class Storage> int DefinedOutside<Storage>::lookup(std::vector<int> const &v) {
    if constexpr (is_dense<Storage>) {
        return 0;
    } else {
        return sum(v);
    }
}
template <class Storage> struct OrdinaryIf {
    int lookup(std::vector<int> const &v, int key) {
        if (is_dense<Storage>) {
            return key;
        }
        return sum(v);
    }
};
template <class Key> struct PlainLambda {
    std::vector<Key> keys;
    int lookup() {
        int found = 0;
        std::for_each(keys.begin(), keys.end(), [&](auto const &) { ++found; });
        return found;
    }
};
template <class... Keys> struct OnlySize {
    int size() { return static_cast<int>(sizeof...(Keys)); }
};
template <class Storage> struct NeverTaken {
    int lookup(std::vector<int> const &v, int key) {
        if constexpr (sizeof(int) == 0) {
            for (int e : v) {
                key += e;
            }
        }
        return key;
    }
};
template <class Storage> struct LookupOverloads {
    int lookup(std::vector<int> const &, int key)
        requires is_dense<Storage>
    {
        return key;
    }
    int lookup(std::vector<int> const &v, int key)
        requires(!is_dense<Storage>)
    {
        for (int e : v) {
            if (e == key) {
                return e;
            }
        }
        return 0;
    }
};

void use_lookups(std::vector<int> const &v) {
    BothUsed<Dense>{}.lookup(v, 1);
    BothUsed<Sparse>{}.lookup(v, 1);
    DenseUsed<Dense>{}.lookup(v, 1);
    NeverTaken<Dense>{}.lookup(v, 1);
    InLambda<Dense>{}.lookup(v);
    EmptyPack<>{}.lookup(v);
    EmptyBases<> empty_bases;
    ImplicitBases<> implicit_bases;
    LocalBases<>{}.run();
    AsArgument<>{}.size();
    InType<>{}.lookup(v);
    OneElement<int>{}.sum(1);
    InArgument<Dense>{}.lookup(v);
    InMember<Dense> in_member;
    InUnion<Dense> in_union;
    DefinedOutside<Dense>{}.lookup(v);
    OrdinaryIf<Dense>{}.lookup(v, 1);
    PlainLambda<int>{}.lookup();
    OnlySize<int>{}.size();
    LookupOverloads<Dense>{}.lookup(v, 1);
}

void use(std::vector<int> &v) {
    Solver<int>{}.call(v);
    Solver<int>{}.call_other();
    Kinds<int> kinds;
    kinds.converted(v, 1L);
    Kinds<int>::Inner{}.nested(v);
    kinds.with_local(v);
    befriended(kinds, v);
    Outside<int>{}.sum(v);
    Outside<int>{}.converted(v, 1L);
    Partial<int *>{}.work(v);
    PartlyUsed<int>{}.used();
    Overloads<int>{}.work(1);
    Constrained<int>{}.work(v);
    Specialized<int>{}.work(v);
    SpecializedMember<int>{}.work(v);
}
} // namespace ex
