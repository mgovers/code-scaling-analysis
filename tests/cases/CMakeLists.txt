# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# Each test case is an OBJECT library, excluded from the default build: the cases are only parsed by the analysis
# (they may not compile yet), but being targets they end up in compile_commands.json with the right flags.
set(CSA_TEST_CASES
    single_file
    minimal
    loops
    recursion
    extensive
    broken
)
set(CSA_ANALYSIS_TARGETS "")

foreach(case IN LISTS CSA_TEST_CASES)
    add_library(case_${case} OBJECT EXCLUDE_FROM_ALL ${case}/${case}.cpp)
    target_compile_features(case_${case} PRIVATE cxx_std_23)
    # no module scanning: keeps module map arguments out of compile_commands.json
    set_target_properties(case_${case} PROPERTIES CXX_SCAN_FOR_MODULES OFF)

    add_custom_target(
        analyze_${case}
        COMMAND
            csa-complexity -p ${CMAKE_BINARY_DIR} --hide-diagnostics
            ${CMAKE_CURRENT_SOURCE_DIR}/${case}/${case}.cpp
        DEPENDS csa-complexity
        COMMENT "Complexity analysis of test case ${case}"
        VERBATIM
        USES_TERMINAL
    )
    list(APPEND CSA_ANALYSIS_TARGETS analyze_${case})
endforeach()

# every test case carries `// CHECK:` expectations that are verified by ctest
if(CSA_BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    foreach(case IN LISTS CSA_TEST_CASES)
        add_test(
            NAME case_${case}
            COMMAND
                ${Python3_EXECUTABLE} -I
                ${PROJECT_SOURCE_DIR}/tests/check_case.py
                $<TARGET_FILE:csa-complexity> ${CMAKE_BINARY_DIR}
                ${CMAKE_CURRENT_SOURCE_DIR}/${case}/${case}.cpp
        )
    endforeach()
endif()

add_custom_target(analyze_cases DEPENDS ${CSA_ANALYSIS_TARGETS})
