# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# Each example is an OBJECT library, excluded from the default build: the examples are only parsed by the analysis
# (they may not compile yet), but being targets they end up in compile_commands.json with the right flags.
set(CSA_EXAMPLES single_file loops recursion)
set(CSA_ANALYSIS_TARGETS "")

foreach(example IN LISTS CSA_EXAMPLES)
    add_library(
        example_${example}
        OBJECT
        EXCLUDE_FROM_ALL
        ${example}/${example}.cpp
    )
    target_compile_features(example_${example} PRIVATE cxx_std_23)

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

add_custom_target(analyze_examples DEPENDS ${CSA_ANALYSIS_TARGETS})
