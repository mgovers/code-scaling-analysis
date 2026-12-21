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
    composition
    partitioned
    hinted
    unhinted
    iterations
    virtual_dispatch
    normalized
    graph_bounds
    cross_file
    deferred_lambda
    ranges_algorithms
    algorithm_names
    iterator_loops
    shared_iterator
    constant_ranges
    slice_search
    template_members
    ordered_containers
    graph_traversal
)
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
endforeach()

# every test case carries `// CHECK:` or `// XFAIL:` expectations that are verified by ctest
add_custom_target(analyze_cases DEPENDS ${CSA_ANALYSIS_TARGETS})
