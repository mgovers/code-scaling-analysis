# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# the symbolic polynomial module is independent of LLVM
add_library(csa_polynomial)
target_sources(csa_polynomial PUBLIC FILE_SET CXX_MODULES FILES polynomial.cppm)
target_compile_features(csa_polynomial PUBLIC cxx_std_23)
target_compile_options(csa_polynomial PRIVATE -Wall -Wextra)

# the Clang AST analysis
add_library(csa_analysis)
target_sources(
    csa_analysis
    PUBLIC
        FILE_SET CXX_MODULES
            FILES
                symbols.cppm
                summary.cppm
                changes.cppm
                ranges.cppm
                counters.cppm
                index_ranges.cppm
                partitions.cppm
                loops.cppm
                library.cppm
                calls.cppm
                cost.cppm
                flags.cppm
                analysis.cppm
)
target_compile_features(csa_analysis PUBLIC cxx_std_23)
target_link_libraries(csa_analysis PUBLIC csa_polynomial)
target_include_directories(
    csa_analysis
    SYSTEM
    PUBLIC ${LLVM_INCLUDE_DIRS} ${CLANG_INCLUDE_DIRS}
)
# one string with all of them: without splitting it, the first macro gets the rest as its value
separate_arguments(llvm_definitions NATIVE_COMMAND "${LLVM_DEFINITIONS}")
target_compile_definitions(csa_analysis PUBLIC ${llvm_definitions})
target_compile_options(csa_analysis PRIVATE -Wall -Wextra)

# LLVM is usually built without RTTI
if(NOT LLVM_ENABLE_RTTI)
    target_compile_options(csa_analysis PUBLIC -fno-rtti)
endif()

# the Clang builtin headers (stddef.h etc.) live in the resource dir of the LLVM installation; its compiler stands in for
# the one that a compilation database names (`clang` rather than `clang++`, which would read C files as C++)
target_compile_definitions(
    csa_analysis
    PRIVATE
        CSA_CLANG_RESOURCE_DIR="${LLVM_LIBRARY_DIR}/clang/${LLVM_VERSION_MAJOR}"
        CSA_CLANG_COMPILER="${LLVM_TOOLS_BINARY_DIR}/clang"
)

if(TARGET clang-cpp AND TARGET LLVM)
    target_link_libraries(csa_analysis PUBLIC clang-cpp LLVM)
else()
    target_link_libraries(
        csa_analysis
        PUBLIC
            clangTooling
            clangFrontend
            clangAST
            clangASTMatchers
            clangBasic
            clangDriver
            clangOptions
            LLVMOption
            LLVMTargetParser
            LLVMSupport
    )
endif()

add_executable(csa-complexity main.cpp)
target_link_libraries(csa-complexity PRIVATE csa_analysis)
target_compile_options(csa-complexity PRIVATE -Wall -Wextra)
