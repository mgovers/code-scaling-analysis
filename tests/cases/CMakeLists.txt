# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# Each test case is an OBJECT library, excluded from the default build: the cases are only parsed by the analysis,
# but being targets they end up in compile_commands.json with the right flags.
# Like tests/test_cases.cpp, this takes every directory <name> as the case <name>/<name>.cpp.
file(
    GLOB CSA_TEST_CASES
    CONFIGURE_DEPENDS
    LIST_DIRECTORIES true
    RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/*
)
list(FILTER CSA_TEST_CASES EXCLUDE REGEX "\\.") # files, such as this one
set(CSA_ANALYSIS_TARGETS "")

foreach(case IN LISTS CSA_TEST_CASES)
    # most cases are one file; `// OPTION: source=` cases have more
    file(
        GLOB sources
        CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/${case}/*.cpp
    )
    add_library(case_${case} OBJECT EXCLUDE_FROM_ALL ${sources})
    target_compile_features(case_${case} PRIVATE cxx_std_23)
    # no module scanning: keeps module map arguments out of compile_commands.json
    set_target_properties(case_${case} PROPERTIES CXX_SCAN_FOR_MODULES OFF)

    add_custom_target(
        analyze_${case}
        COMMAND
            csa-complexity -p ${CMAKE_BINARY_DIR} --hide-diagnostics ${sources}
        DEPENDS csa-complexity
        COMMENT "Complexity analysis of test case ${case}"
        VERBATIM
        USES_TERMINAL
    )
    list(APPEND CSA_ANALYSIS_TARGETS analyze_${case})

    # verifies the `// CHECK:` and `// XFAIL:` expectations of the case. `-scfl=1`: subcases within it are not filtered
    add_test(
        NAME case_${case}
        COMMAND csa_tests "-tc=${CSA_CASES_TEST}" -sc=${case} -scfl=1
    )
    set_tests_properties(
        case_${case}
        PROPERTIES
            # doctest passes if no test has the name CSA_CASES_TEST; without the case, that test fails itself
            FAIL_REGULAR_EXPRESSION "test cases: +0 "
            TIMEOUT ${CSA_TEST_TIMEOUT}
    )
endforeach()

# the list above is made when CMake runs, which ctest does not do
add_test(
    NAME csa_cases_complete
    COMMAND
        ${CMAKE_COMMAND} "-DCASES=${CSA_TEST_CASES}"
        -DCASES_DIR=${CMAKE_CURRENT_SOURCE_DIR} -P
        ${CMAKE_CURRENT_SOURCE_DIR}/../check_cases.cmake
)
set_tests_properties(csa_cases_complete PROPERTIES TIMEOUT ${CSA_TEST_TIMEOUT})

add_custom_target(analyze_cases DEPENDS ${CSA_ANALYSIS_TARGETS})
