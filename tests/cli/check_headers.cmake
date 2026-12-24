# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# Test that csa-complexity gets through the headers of the standard library. The results depend on the version of the
# library, so this only checks that there are some.
# Invoked as `cmake -DCSA=<tool> -DSOURCE_DIR=<tests/cli> -P check_headers.cmake`.

if(NOT CSA OR NOT SOURCE_DIR)
    message(
        FATAL_ERROR
        "usage: cmake -DCSA=<csa-complexity> -DSOURCE_DIR=<tests/cli> -P check_headers.cmake"
    )
endif()

set(WORK_DIR "${SOURCE_DIR}")
include("${CMAKE_CURRENT_LIST_DIR}/helpers.cmake")

run(0 --path-filter=/include/ headers.cpp -- -std=c++23)
# such as a header that does not exist: the analysis would miss the ones after it
if(err MATCHES "compile errors")
    message(FATAL_ERROR "${err}")
endif()
# from two headers that crashed the tool before. The output is too long to print
foreach(function IN ITEMS "std::format" "std::regex_match")
    if(NOT out MATCHES "[0-9]: ${function}\n")
        message(FATAL_ERROR "no results for ${function}")
    endif()
endforeach()
