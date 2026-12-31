# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

include(FetchContent)
# at least 2.5: older ones include <ciso646>, which gives a warning since C++20
FetchContent_Declare(
    doctest
    URL https://github.com/doctest/doctest/archive/refs/tags/v2.5.3.tar.gz
    URL_HASH
        SHA256=174ebc4e769928959614789c5b4e9c3d0a0f81a62bb608756b127bfebfb21331
    EXCLUDE_FROM_ALL
    SYSTEM
    FIND_PACKAGE_ARGS 2.5 CONFIG
)
FetchContent_MakeAvailable(doctest)

add_executable(
    csa_tests
    test_main.cpp
    test_polynomial.cpp
    test_flags.cpp
    test_cases.cpp
)
target_link_libraries(csa_tests PRIVATE csa_analysis doctest::doctest)
target_compile_options(csa_tests PRIVATE -Wall -Wextra)
target_compile_definitions(
    csa_tests
    PRIVATE CSA_TEST_CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/cases"
)

# all but the test cases, which are tests of their own: see cases/CMakeLists.txt
set(CSA_CASES_TEST "Complexity of the test cases")
add_test(NAME csa_tests COMMAND csa_tests "-tce=${CSA_CASES_TEST}")

# command line regression: text and JSON output, and --path-filter for functions in headers
add_test(
    NAME csa_complexity_cli
    COMMAND
        ${CMAKE_COMMAND} -DCSA=$<TARGET_FILE:csa-complexity>
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/cli -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli/check_cli.cmake
)

# no crash on the headers of the standard library
add_test(
    NAME csa_complexity_headers
    COMMAND
        ${CMAKE_COMMAND} -DCSA=$<TARGET_FILE:csa-complexity>
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/cli -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli/check_headers.cmake
)

# untrusted input: compiler flags that run a program or write a file, and the exit status
add_test(
    NAME csa_complexity_input
    COMMAND
        ${CMAKE_COMMAND} -DCSA=$<TARGET_FILE:csa-complexity>
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/input -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli/check_input.cmake
)

# comparing two results, with the version of Python from pyproject.toml
find_package(Python3 3.14 REQUIRED COMPONENTS Interpreter)
add_test(
    NAME csa_compare
    COMMAND
        ${CMAKE_COMMAND} -E env CSA=$<TARGET_FILE:csa-complexity>
        ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/compare/test_compare.py
)
# comparing two versions of the tool
set(CSA_COMPARE_TOOLS
    ${CMAKE_COMMAND}
    -E
    env
    CSA=$<TARGET_FILE:csa-complexity>
    ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/compare/test_compare_tools.py
)
# these wait for made-up tools that are slow; the last test runs every class that is not named here
set(CSA_SLOW_CLASSES SlowerTest NoiseTest TimeLimitTest)
foreach(class IN LISTS CSA_SLOW_CLASSES)
    add_test(
        NAME csa_compare_tools_${class}
        COMMAND ${CSA_COMPARE_TOOLS} ${class}
    )
endforeach()
add_test(
    NAME csa_compare_tools
    COMMAND ${CSA_COMPARE_TOOLS} --without ${CSA_SLOW_CLASSES}
)

# whether two versions of the tool have to be compared
add_test(
    NAME csa_needs_comparison
    COMMAND
        ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/compare/test_needs_comparison.py
)

# whether a stored tool is the same as the one that would be built
add_test(
    NAME csa_tool_key
    COMMAND
        ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/compare/test_tool_key.py
)

# which files clang-tidy checks
add_test(
    NAME csa_check_tidy
    COMMAND
        ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tidy/test_check_tidy.py
)

# In seconds, for each test above and each case. The scripts also limit each run of the tool.
set(CSA_TEST_TIMEOUT 300)
get_directory_property(tests TESTS)
set_tests_properties(${tests} PROPERTIES TIMEOUT ${CSA_TEST_TIMEOUT})

# the cases are code to analyze, in which a warning is no mistake
set(CMAKE_COMPILE_WARNING_AS_ERROR OFF)
add_subdirectory(cases)
add_subdirectory(counted)
