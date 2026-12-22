# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# Regression test for the csa-complexity command line: runs the tool on the sparse snippet in text and JSON mode and
# checks the output. Invoked as `cmake -DCSA=<tool> -DSOURCE_DIR=<tests/cli> -P check_cli.cmake`.

if(NOT CSA OR NOT SOURCE_DIR)
    message(
        FATAL_ERROR
        "usage: cmake -DCSA=<csa-complexity> -DSOURCE_DIR=<tests/cli> -P check_cli.cmake"
    )
endif()

set(SOURCE "${SOURCE_DIR}/sparse.cpp")
set(HEADER_FILTER "cli/sparse.hpp")
set(HEADER_FUNCTION "grid::injected_current")
set(HEADER_BIGO "O(total(y_bus.row_indptr[...]) + y_bus.n_bus)")

# text mode: the main file's function is reported, the header function only with --path-filter
execute_process(
    COMMAND "${CSA}" --hide-diagnostics "${SOURCE}" -- -std=c++23
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE text
    ERROR_VARIABLE err
)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "text run failed (${rc}):\n${err}")
endif()
if(NOT text MATCHES "sparse\\.cpp:[0-9]+: iterate\n")
    message(FATAL_ERROR "text output lacks the iterate entry:\n${text}")
endif()
if(text MATCHES "${HEADER_FUNCTION}")
    message(
        FATAL_ERROR
        "header function reported without --path-filter:\n${text}"
    )
endif()

# with --path-filter the header function is analyzed too, with its cost
execute_process(
    COMMAND
        "${CSA}" --hide-diagnostics --path-filter=${HEADER_FILTER} "${SOURCE}"
        -- -std=c++23
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE filtered
    ERROR_VARIABLE err
)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "filtered text run failed (${rc}):\n${err}")
endif()
string(FIND "${filtered}" "${HEADER_FUNCTION}" pos)
if(pos LESS 0)
    message(
        FATAL_ERROR
        "--path-filter does not include ${HEADER_FUNCTION}:\n${filtered}"
    )
endif()
string(FIND "${filtered}" "${HEADER_BIGO}" pos)
if(pos LESS 0)
    message(
        FATAL_ERROR
        "text output lacks the expected cost of ${HEADER_FUNCTION}:\n${filtered}"
    )
endif()

# JSON mode: must parse, and carry the same entries with their class
execute_process(
    COMMAND
        "${CSA}" --hide-diagnostics --json --path-filter=${HEADER_FILTER}
        "${SOURCE}" -- -std=c++23
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE json
    ERROR_VARIABLE err
)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "JSON run failed (${rc}):\n${err}")
endif()
string(JSON count LENGTH "${json}")
if(NOT count EQUAL 2)
    message(FATAL_ERROR "expected 2 JSON entries, got ${count}:\n${json}")
endif()
set(found FALSE)
math(EXPR last "${count} - 1")
foreach(i RANGE ${last})
    string(JSON name GET "${json}" ${i} function)
    if(name STREQUAL "${HEADER_FUNCTION}")
        set(found TRUE)
        string(JSON big_o GET "${json}" ${i} big_o)
        string(JSON cls GET "${json}" ${i} class)
        string(JSON recursive GET "${json}" ${i} recursive)
        if(NOT big_o STREQUAL "${HEADER_BIGO}")
            message(FATAL_ERROR "JSON big_o of ${name} is '${big_o}'")
        endif()
        if(NOT cls STREQUAL "linear")
            message(
                FATAL_ERROR
                "JSON class of ${name} is '${cls}', expected linear"
            )
        endif()
        string(JSON incomplete GET "${json}" ${i} incomplete)
        string(JSON unknown GET "${json}" ${i} unknown)
        string(JSON not_counted GET "${json}" ${i} not_counted)
        if(NOT "${incomplete} ${unknown} ${not_counted}" STREQUAL "OFF [] []")
            message(
                FATAL_ERROR
                "JSON of ${name} is not complete: ${incomplete} ${unknown} ${not_counted}"
            )
        endif()
        if(NOT recursive STREQUAL "OFF")
            message(
                FATAL_ERROR
                "JSON recursive of ${name} is '${recursive}', expected false"
            )
        endif()
    endif()
endforeach()
if(NOT found)
    message(FATAL_ERROR "JSON output lacks ${HEADER_FUNCTION}:\n${json}")
endif()

# results that do not cover everything say so, and what is not known can be filled in
set(UNKNOWN "${SOURCE_DIR}/unknown.cpp")
execute_process(
    COMMAND "${CSA}" --hide-diagnostics "${UNKNOWN}" -- -std=c++23
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE text
    ERROR_VARIABLE err
)
foreach(
    expected
    "class = at least linear O(n*unknown(lib::solve))\n"
    "class = at least constant O(1)\n    not counted = std::vector::vector\n"
    "class = linear O(n)\n"
)
    string(FIND "${text}" "${expected}" pos)
    if(NOT rc EQUAL 0 OR pos LESS 0)
        message(FATAL_ERROR "text output lacks '${expected}':\n${text}${err}")
    endif()
endforeach()

execute_process(
    COMMAND "${CSA}" --hide-diagnostics --json "${UNKNOWN}" -- -std=c++23
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE json
    ERROR_VARIABLE err
)
string(JSON unknown GET "${json}" 0 unknown 0)
string(JSON incomplete GET "${json}" 0 incomplete)
string(JSON not_counted GET "${json}" 1 not_counted 0)
if(
    NOT "${incomplete} ${unknown} ${not_counted}"
        STREQUAL
        "ON unknown(lib::solve) std::vector::vector"
)
    message(FATAL_ERROR "JSON does not say what is missing:\n${json}${err}")
endif()

execute_process(
    COMMAND
        "${CSA}" --hide-diagnostics --json "--bound=unknown(lib::solve)=m^2"
        "${UNKNOWN}" -- -std=c++23
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE json
    ERROR_VARIABLE err
)
string(JSON big_o GET "${json}" 0 big_o)
string(JSON incomplete GET "${json}" 0 incomplete)
if(NOT "${big_o} ${incomplete}" STREQUAL "O(m^2*n) OFF")
    message(FATAL_ERROR "--bound does not fill in an unknown:\n${json}${err}")
endif()

# The names of lambdas and of classes without a name say where these are, but not in which directory. The file of the
# function itself is still a path.
execute_process(
    COMMAND
        "${CSA}" --hide-diagnostics --json "${SOURCE_DIR}/names.cpp" --
        -std=c++23
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE json
    ERROR_VARIABLE err
)
foreach(
    expected
    "\"function\": \"apply<(lambda at names.cpp:15:11)>\", \"file\": \"${SOURCE_DIR}/names.cpp\""
    "\"function\": \"copied<(unnamed struct at names.cpp:8:1)>\""
)
    string(FIND "${json}" "${expected}" pos)
    if(NOT rc EQUAL 0 OR pos LESS 0)
        message(FATAL_ERROR "JSON output lacks '${expected}':\n${json}${err}")
    endif()
endforeach()
