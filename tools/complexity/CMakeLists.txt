# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

add_executable(csa-complexity main.cpp)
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
