# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

add_executable(test_polynomial test_polynomial.cpp)
target_link_libraries(test_polynomial PRIVATE csa_polynomial)
add_test(NAME polynomial COMMAND test_polynomial)

add_subdirectory(cases)
