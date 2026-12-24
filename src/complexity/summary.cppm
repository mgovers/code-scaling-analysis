// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What the analysis knows about a function once its body has been visited. It does not refer to the AST.
module;

#include <optional>
#include <set>
#include <string>
#include <vector>

export module csa.summary;

import csa.polynomial;

namespace csa {

// Everything a caller needs to know, and what is remembered per function.
export struct FunctionSummary {
    std::vector<std::optional<VariableId>> params; // the variables in `cost` that are parameters, by position
    Poly cost;                                     // in terms of the parameters and other variables of the function
    std::set<std::string> notCounted;              // calls whose cost is left out of `cost`, and is not constant
    std::set<std::string> copies;                  // functions that copy a container, of which `cost` has the size
    bool recursive = false;                        // it takes part in a recursion, or calls a function that does
};

} // namespace csa
