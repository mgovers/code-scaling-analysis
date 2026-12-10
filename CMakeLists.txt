# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

cmake_minimum_required(VERSION 3.28) # C++ modules
project(code-scaling-analysis LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(
    CSA_BUILD_EXAMPLES
    "Build the examples and the analysis targets for them"
    ON
)

find_package(LLVM REQUIRED CONFIG)
find_package(Clang REQUIRED CONFIG)
message(
    STATUS
    "Using LLVM ${LLVM_PACKAGE_VERSION} (${LLVM_DIR}), Clang (${Clang_DIR})"
)

add_subdirectory(tools/complexity)

option(CSA_BUILD_TESTING "Enable the tests" ON)
if(CSA_BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()

if(CSA_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
