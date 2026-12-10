# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# the symbolic polynomial module is independent of LLVM and unit tested separately
add_library(csa_polynomial)
target_sources(csa_polynomial PUBLIC FILE_SET CXX_MODULES FILES polynomial.cppm)
target_compile_features(csa_polynomial PUBLIC cxx_std_23)

add_executable(csa-complexity main.cpp)
target_sources(csa-complexity PRIVATE FILE_SET CXX_MODULES FILES analysis.cppm)
target_compile_features(csa-complexity PRIVATE cxx_std_23)
target_link_libraries(csa-complexity PRIVATE csa_polynomial)
target_include_directories(
    csa-complexity
    SYSTEM
    PRIVATE ${LLVM_INCLUDE_DIRS} ${CLANG_INCLUDE_DIRS}
)
target_compile_definitions(csa-complexity PRIVATE ${LLVM_DEFINITIONS})
target_compile_options(csa-complexity PRIVATE -Wall -Wextra)

# LLVM is usually built without RTTI
if(NOT LLVM_ENABLE_RTTI)
    target_compile_options(csa-complexity PRIVATE -fno-rtti)
endif()

# the Clang builtin headers (stddef.h etc.) live in the resource dir of the LLVM installation
set(CSA_CLANG_RESOURCE_DIR "${LLVM_LIBRARY_DIR}/clang/${LLVM_VERSION_MAJOR}")
target_compile_definitions(
    csa-complexity
    PRIVATE CSA_CLANG_RESOURCE_DIR="${CSA_CLANG_RESOURCE_DIR}"
)

if(TARGET clang-cpp AND TARGET LLVM)
    target_link_libraries(csa-complexity PRIVATE clang-cpp LLVM)
else()
    target_link_libraries(
        csa-complexity
        PRIVATE
            clangTooling
            clangFrontend
            clangAST
            clangASTMatchers
            clangBasic
            LLVMSupport
    )
endif()
