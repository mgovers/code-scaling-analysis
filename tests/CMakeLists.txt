# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

include(FetchContent)
FetchContent_Declare(
    doctest
    URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.11.tar.gz
    URL_HASH
        SHA256=632ed2c05a7f53fa961381497bf8069093f0d6628c5f26286161fbd32a560186
    FIND_PACKAGE_ARGS CONFIG
)
# doctest 2.4.11 still declares a CMake minimum version that CMake 4 no longer accepts
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
FetchContent_MakeAvailable(doctest)
unset(CMAKE_POLICY_VERSION_MINIMUM)

add_executable(
    csa_tests
    test_main.cpp
    test_polynomial.cpp
    test_flags.cpp
    test_cases.cpp
)
target_link_libraries(csa_tests PRIVATE csa_analysis doctest::doctest)
target_compile_definitions(
    csa_tests
    PRIVATE CSA_TEST_CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/cases"
)

add_test(NAME csa_tests COMMAND csa_tests)

# command line regression: text and JSON output, and --path-filter for functions in headers
add_test(
    NAME csa_complexity_cli
    COMMAND
        ${CMAKE_COMMAND} -DCSA=$<TARGET_FILE:csa-complexity>
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/cli -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli/check_cli.cmake
)

# untrusted input: compiler flags that run a program or write a file, and the exit status
add_test(
    NAME csa_complexity_input
    COMMAND
        ${CMAKE_COMMAND} -DCSA=$<TARGET_FILE:csa-complexity>
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/input -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli/check_input.cmake
)

# comparing two results. tomllib came with Python 3.11
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
add_test(
    NAME csa_compare
    COMMAND
        ${CMAKE_COMMAND} -E env CSA=$<TARGET_FILE:csa-complexity>
        ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/compare/test_compare.py
)
# comparing two versions of the tool
add_test(
    NAME csa_compare_tools
    COMMAND
        ${CMAKE_COMMAND} -E env CSA=$<TARGET_FILE:csa-complexity>
        ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/compare/test_compare_tools.py
)

add_subdirectory(cases)
