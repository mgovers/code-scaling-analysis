# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

include(FetchContent)
FetchContent_Declare(
    doctest
    URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.11.tar.gz
    FIND_PACKAGE_ARGS CONFIG
)
# doctest 2.4.11 still declares a CMake minimum version that CMake 4 no longer accepts
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
FetchContent_MakeAvailable(doctest)
unset(CMAKE_POLICY_VERSION_MINIMUM)

add_executable(csa_tests test_main.cpp test_polynomial.cpp test_cases.cpp)
target_link_libraries(csa_tests PRIVATE csa_analysis doctest::doctest)
target_compile_definitions(
    csa_tests
    PRIVATE CSA_TEST_CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/cases"
)

add_test(NAME csa_tests COMMAND csa_tests)

add_subdirectory(cases)
