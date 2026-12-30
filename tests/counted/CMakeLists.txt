# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# Runs functions of the test cases and compares the counted steps with the prediction. Only on request, with
# `--target counted_tests`: neither the default build nor ctest includes it.
add_executable(count_steps EXCLUDE_FROM_ALL count_steps.cpp)
target_compile_features(count_steps PRIVATE cxx_std_23)
set_target_properties(count_steps PROPERTIES CXX_SCAN_FOR_MODULES OFF)
# Clang calls __sanitizer_cov_trace_pc at every edge between blocks of code. Without optimization, and without leaving
# out edges that follow from others, each iteration of a loop as it is written gives at least one call.
target_compile_options(
    count_steps
    PRIVATE -O0 -fsanitize-coverage=edge,no-prune,trace-pc
)

add_custom_target(
    counted_tests
    COMMAND
        ${CMAKE_COMMAND} -E env CSA=$<TARGET_FILE:csa-complexity>
        COUNT_STEPS=$<TARGET_FILE:count_steps> ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_counted.py
    DEPENDS csa-complexity count_steps
    COMMENT "Comparing counted steps with the predictions"
    VERBATIM
    USES_TERMINAL
)
