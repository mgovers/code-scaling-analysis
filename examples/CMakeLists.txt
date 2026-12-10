# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# Each example is an OBJECT library, excluded from the default build: the examples are only parsed by the analysis
# (they may not compile yet), but being targets they end up in compile_commands.json with the right flags.
set(CSA_EXAMPLES
    single_file
    minimal
    loops
    recursion
    extensive
    broken
)
set(CSA_ANALYSIS_TARGETS "")

foreach(example IN LISTS CSA_EXAMPLES)
    add_library(
        example_${example}
        OBJECT
        EXCLUDE_FROM_ALL
        ${example}/${example}.cpp
    )
    target_compile_features(example_${example} PRIVATE cxx_std_23)
    # no module scanning: keeps module map arguments out of compile_commands.json
    set_target_properties(
        example_${example}
        PROPERTIES CXX_SCAN_FOR_MODULES OFF
    )

    add_custom_target(
        analyze_${example}
        COMMAND
            csa-complexity -p ${CMAKE_BINARY_DIR} --hide-diagnostics
            ${CMAKE_CURRENT_SOURCE_DIR}/${example}/${example}.cpp
        DEPENDS csa-complexity
        COMMENT "Complexity analysis of example ${example}"
        VERBATIM
        USES_TERMINAL
    )
    list(APPEND CSA_ANALYSIS_TARGETS analyze_${example})
endforeach()

# every example carries `// CHECK:` expectations that are verified by ctest
if(CSA_BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    foreach(example IN LISTS CSA_EXAMPLES)
        add_test(
            NAME example_${example}
            COMMAND
                ${Python3_EXECUTABLE} -I
                ${PROJECT_SOURCE_DIR}/tests/check_examples.py
                $<TARGET_FILE:csa-complexity> ${CMAKE_BINARY_DIR}
                ${CMAKE_CURRENT_SOURCE_DIR}/${example}/${example}.cpp
        )
    endforeach()
endif()

add_custom_target(analyze_examples DEPENDS ${CSA_ANALYSIS_TARGETS})
