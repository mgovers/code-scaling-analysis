# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# Test of the text and JSON output of csa-complexity.
# Invoked as `cmake -DCSA=<tool> -DSOURCE_DIR=<tests/cli> -P check_cli.cmake`.

if(NOT CSA OR NOT SOURCE_DIR)
    message(
        FATAL_ERROR
        "usage: cmake -DCSA=<csa-complexity> -DSOURCE_DIR=<tests/cli> -P check_cli.cmake"
    )
endif()

set(WORK_DIR "${SOURCE_DIR}")
include("${CMAKE_CURRENT_LIST_DIR}/helpers.cmake")

function(expect_equal actual expected)
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR "'${actual}' is not '${expected}':\n${out}${err}")
    endif()
endfunction()

# sets each of the fields to its value in entry `i` of the JSON output
function(get_fields i)
    foreach(field IN LISTS ARGN)
        string(JSON value GET "${out}" ${i} ${field})
        set(${field} "${value}" PARENT_SCOPE)
    endforeach()
endfunction()

# a function in a header is only reported with --path-filter
set(HEADER_FUNCTION "grid::injected_current")
set(HEADER_BIGO "O(total(y_bus.row_indptr[...]) + y_bus.n_bus)")
run(0 --hide-diagnostics sparse.cpp -- -std=c++23)
if(NOT out MATCHES "sparse\\.cpp:[0-9]+: iterate\n")
    message(FATAL_ERROR "text output lacks the iterate entry:\n${out}")
endif()
if(out MATCHES "${HEADER_FUNCTION}")
    message(FATAL_ERROR "header function without --path-filter:\n${out}")
endif()

set(filtered --hide-diagnostics --path-filter=cli/sparse.hpp sparse.cpp)
run(0 ${filtered} -- -std=c++23)
expect("${out}" "${HEADER_FUNCTION}")
expect("${out}" "${HEADER_BIGO}")

run(0 --json ${filtered} -- -std=c++23)
string(JSON count LENGTH "${out}")
expect_equal("${count}" 2)
get_fields(0 function)
if(function STREQUAL HEADER_FUNCTION)
    set(i 0)
else()
    set(i 1)
endif()
get_fields(
    ${i}
    function
    big_o
    class
    recursive
    incomplete
    unknown
    not_counted
)
expect_equal(
    "${function} ${big_o} ${class} ${recursive} ${incomplete} ${unknown} ${not_counted}"
    "${HEADER_FUNCTION} ${HEADER_BIGO} linear OFF OFF [] []"
)

# results that do not cover everything say so, and what is not known can be filled in
run(0 --hide-diagnostics unknown.cpp -- -std=c++23)
expect("${out}" "class = at least linear O(n*unknown(lib::solve))\n")
expect(
    "${out}"
    "class = at least constant O(1)\n    not counted = std::vector::vector\n"
)
expect("${out}" "class = linear O(n)\n")

run(0
    --hide-diagnostics
    --json
    unknown.cpp
    --
    -std=c++23
)
string(JSON unknown GET "${out}" 0 unknown 0)
string(JSON not_counted GET "${out}" 1 not_counted 0)
get_fields(0 incomplete)
expect_equal(
    "${incomplete} ${unknown} ${not_counted}"
    "ON unknown(lib::solve) std::vector::vector"
)

run(0
    --hide-diagnostics
    --json
    "--bound=unknown(lib::solve)=m^2"
    unknown.cpp
    --
    -std=c++23
)
get_fields(0 big_o incomplete)
expect_equal("${big_o} ${incomplete}" "O(m^2*n) OFF")

# a number that is read through an iterator can be negative
run(0 --hide-diagnostics kept_place.cpp -- -std=c++23)
expect("${out}" "class = linear O(*f)\n")

# functions that a view keeps are named, with what keeps them
run(0 --hide-diagnostics views.cpp -- -std=c++23)
expect(
    "${out}"
    "class = at least constant O(1)\n    not counted = (lambda in std::ranges::views::transform), (sum in std::ranges::views::filter)\n"
)
expect(
    "${out}"
    "(lambda in std::ranges::views::transform, for sizes that change on the way)"
)

# The names of lambdas and of classes without a name say where these are, but not in which directory. The file of the
# function itself is still a path.
run(0
    --hide-diagnostics
    --json
    "${SOURCE_DIR}/names.cpp"
    --
    -std=c++23
)
string(JSON last LENGTH "${out}")
math(EXPR last "${last} - 1")
set(entries "")
foreach(i RANGE ${last})
    get_fields(${i} function source parameters file)
    string(APPEND entries "${function} | ${source} | ${parameters}\n")
    expect_equal("${file}" "${SOURCE_DIR}/names.cpp")
endforeach()
# `source` is the same for all instances of a template, and `parameters` tells overloads apart
foreach(
    expected
    "apply<(lambda at names.cpp:35:11)> | apply | ((lambda at names.cpp:35:11))\n"
    "copied<(unnamed struct at names.cpp:8:1)> | copied | "
    "Box<int>::~Box | (anonymous namespace)::Box::~Box | ()\n"
    "NeverUsed::~NeverUsed<T> | (anonymous namespace)::NeverUsed::~NeverUsed | ()\n"
    "Box<int>::get | (anonymous namespace)::Box::get | (int, const char *, ...) const &\n"
    "Box<int>::get | (anonymous namespace)::Box::get | () &\n"
    "Box<int>::operator int *<int> | (anonymous namespace)::Box::operator U * | ()\n"
    "Box<int>::operator int | (anonymous namespace)::Box::operator T | () const\n"
    "NeverUsed::operator type-parameter-0-0 | (anonymous namespace)::NeverUsed::operator T | () const\n"
    "Box<int>::operator<<<long> | (anonymous namespace)::Box::operator<< | (long)\n"
    "{\"a<b\"}> | (anonymous namespace)::titled | (int)\n"
)
    expect("${entries}" "${expected}")
endforeach()

# the terms of the formula as data: m*n^2 + unknown(work), then count(v)*log(count(v)), then a constant
run(0 --hide-diagnostics --json terms.cpp --)
set(terms "")
foreach(i RANGE 2)
    foreach(t RANGE 1)
        foreach(f RANGE 1)
            string(
                JSON symbol
                ERROR_VARIABLE none
                GET "${out}"
                ${i}
                terms
                ${t}
                ${f}
                symbol
            )
            if(none STREQUAL "NOTFOUND")
                foreach(field IN ITEMS kind log exponent)
                    string(
                        JSON ${field}
                        GET "${out}"
                        ${i}
                        terms
                        ${t}
                        ${f}
                        ${field}
                    )
                endforeach()
                string(APPEND terms "${symbol} ${kind} ${log} ${exponent}, ")
            endif()
        endforeach()
    endforeach()
    string(JSON count LENGTH "${out}" ${i} terms)
    string(APPEND terms "${count} terms\n")
endforeach()
set(expected
    "m plain OFF 1, n plain OFF 2, unknown(work) unknown OFF 1, 2 terms\n"
    "count(v) count OFF 1, count(v) count ON 1, 1 terms\n"
    "1 terms\n"
)
list(JOIN expected "" expected)
expect_equal("${terms}" "${expected}")

# What has no name of its own has a place, which is another one for each: how many there are per function, by hand. The
# formula does not show it.
run(0 --hide-diagnostics --json places.cpp --)
string(JSON last LENGTH "${out}")
math(EXPR last "${last} - 1")
set(counts "")
foreach(i RANGE ${last})
    string(JSON function GET "${out}" ${i} function)
    string(JSON terms GET "${out}" ${i} terms)
    string(
        REGEX MATCHALL "\"place\" : \"[^\"]*/places.cpp:[0-9]+:[0-9]+[^\"]*\""
        places
        "${terms}"
    )
    list(REMOVE_DUPLICATES places)
    list(LENGTH places count)
    string(APPEND counts "${function} ${count}\n")
endforeach()
foreach(
    expected
    "on_one_line 2\n"
    "instances 1\n"
    "two_paths 1\n"
    "in_a_macro 2\n"
    "calls_in_one_expression 2\n"
    "recursions 2\n"
)
    expect("${counts}" "${expected}")
endforeach()
