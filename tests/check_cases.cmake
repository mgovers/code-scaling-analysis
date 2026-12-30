# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# Checks that every directory with a test case has a test of its own.
# Invoked as `cmake -DCASES=<names> -DCASES_DIR=<tests/cases> -P check_cases.cmake`.

file(GLOB found LIST_DIRECTORIES true RELATIVE "${CASES_DIR}" "${CASES_DIR}/*")
foreach(name IN LISTS found)
    if(IS_DIRECTORY "${CASES_DIR}/${name}" AND NOT name IN_LIST CASES)
        list(APPEND missing "${name}")
    endif()
endforeach()
if(missing OR NOT CASES)
    message(
        FATAL_ERROR
        "no test for: ${missing}. Build again, which runs CMake."
    )
endif()
