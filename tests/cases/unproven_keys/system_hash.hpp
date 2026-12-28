// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A library that is used as a system library, as with -isystem, but that is not the standard library.
#pragma once
#pragma GCC system_header

#include <cstddef>
#include <functional>

namespace other {
enum class Id { first, second };
inline int size = 10;
} // namespace other

namespace std {
extern "C++" {
template <class T> struct in_a_block {
    T get() const { return T{}; }
};
}
} // namespace std

template <> struct std::hash<other::Id> {
    std::size_t operator()(other::Id id) const noexcept {
        std::size_t result = static_cast<std::size_t>(id);
        for (int i = 0; i < other::size; ++i) {
            result = result * 31 + 7;
        }
        return result;
    }
};
