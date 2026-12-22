// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

#include <doctest/doctest.h>

#include <string>
#include <vector>

import csa.flags;

namespace {
using Flags = std::vector<std::string>;

struct Filtered {
    Flags kept; // without the compiler and the file
    Flags dropped;
};

Filtered filter(Flags const &flags, std::string const &file = "src/a.cpp") {
    Flags commandLine{"/untrusted/bin/clang++"};
    commandLine.insert(commandLine.end(), flags.begin(), flags.end());
    Filtered result;
    auto const allowed = csa::allowedFlags(commandLine, file, "/trusted/clang", result.dropped);
    REQUIRE(allowed.size() >= 3);
    CHECK(allowed.front() == "/trusted/clang");
    CHECK(Flags(allowed.end() - 2, allowed.end()) == Flags{"--", file});
    result.kept.assign(allowed.begin() + 1, allowed.end() - 2);
    return result;
}

void checkDropped(Flags const &flags, Flags const &reported) {
    auto const [kept, dropped] = filter(flags);
    CAPTURE(flags.front());
    CHECK(kept == Flags{});
    CHECK(dropped == reported);
}
} // namespace

TEST_CASE("Flags that affect parsing are passed on") {
    // `render`: the driver's own spelling, with a separate value where it has one
    auto const [kept, dropped] = filter({"-Iinc",
                                         "-isystem",
                                         "sys",
                                         "-DX=1",
                                         "-D",
                                         "Y",
                                         "-UZ",
                                         "-std=c++23",
                                         "-stdlib=libc++",
                                         "-fno-exceptions",
                                         "-O3",
                                         "-mavx2",
                                         "-march=native",
                                         "-fPIC",
                                         "-fopenmp",
                                         "-Wall",
                                         "-Wno-error=foo",
                                         "--sysroot=/s",
                                         "-x",
                                         "c++",
                                         "--target=aarch64-linux-gnu"});
    CHECK(dropped == Flags{});
    CHECK(kept == Flags{"-I",
                        "inc",
                        "-isystem",
                        "sys",
                        "-D",
                        "X=1",
                        "-D",
                        "Y",
                        "-U",
                        "Z",
                        "-std=c++23",
                        "-stdlib=libc++",
                        "-fno-exceptions",
                        "-O3",
                        "-mavx2",
                        "-march=native",
                        "-fPIC",
                        "-fopenmp",
                        "-Wall",
                        "-Wno-error=foo",
                        "--sysroot=/s",
                        "-x",
                        "c++",
                        "--target=aarch64-linux-gnu"});
}

TEST_CASE("Included headers bypass the driver's search for a precompiled header") {
    Flags const expected{"-Xclang", "-include", "-Xclang", "pch.hxx"};
    CHECK(filter({"-include", "pch.hxx"}).kept == expected);

    auto const [kept, dropped] = filter(
        {"-Xclang", "-include-pch", "-Xclang", "pch.hxx.pch", "-Xclang", "-include", "-Xclang", "pch.hxx"}); // CMake
    CHECK(kept == expected);
    CHECK(dropped == Flags{"-Xclang -include-pch", "-Xclang pch.hxx.pch"});
}

TEST_CASE("Every flag on the list is passed on") {
    for (std::string const flag : {"-nostdinc",
                                   "-nostdinc++",
                                   "-nostdlibinc",
                                   "-nobuiltininc",
                                   "--embed-dir=x",
                                   "-Fx",
                                   "--sysroot=/s",
                                   "-stdlib=libc++",
                                   "--gcc-toolchain=/g",
                                   "--gcc-install-dir=/g",
                                   "--gcc-triple=x86_64-linux-gnu",
                                   "-fexperimental-library",
                                   "-undef",
                                   "-std=gnu++20",
                                   "-ansi",
                                   "-ftrigraphs",
                                   "-fno-trigraphs",
                                   "-fexceptions",
                                   "-fno-exceptions",
                                   "-fcxx-exceptions",
                                   "-fno-cxx-exceptions",
                                   "-frtti",
                                   "-fno-rtti",
                                   "-faccess-control",
                                   "-fno-access-control",
                                   "-fsanitize=address,undefined",
                                   "-fno-sanitize=vptr",
                                   "-fchar8_t",
                                   "-fno-char8_t",
                                   "-fsigned-char",
                                   "-fno-signed-char",
                                   "-funsigned-char",
                                   "-fno-unsigned-char",
                                   "-fshort-wchar",
                                   "-fno-short-wchar",
                                   "-fshort-enums",
                                   "-fno-short-enums",
                                   "-fms-extensions",
                                   "-fno-ms-extensions",
                                   "-fms-compatibility",
                                   "-fno-ms-compatibility",
                                   "-fms-compatibility-version=19",
                                   "-fgnuc-version=5",
                                   "-fdelayed-template-parsing",
                                   "-fno-delayed-template-parsing",
                                   "-fgnu-keywords",
                                   "-fno-gnu-keywords",
                                   "-fasm",
                                   "-fno-asm",
                                   "-fdeclspec",
                                   "-fno-declspec",
                                   "-foperator-names",
                                   "-fno-operator-names",
                                   "-fdollars-in-identifiers",
                                   "-fno-dollars-in-identifiers",
                                   "-fblocks",
                                   "-fno-blocks",
                                   "-fcoroutines",
                                   "-fno-coroutines",
                                   "-freflection",
                                   "-fsized-deallocation",
                                   "-fno-sized-deallocation",
                                   "-faligned-allocation",
                                   "-fno-aligned-allocation",
                                   "-fnew-alignment=16",
                                   "-fthreadsafe-statics",
                                   "-fno-threadsafe-statics",
                                   "-fstrict-flex-arrays=3",
                                   "-ffreestanding",
                                   "-fhosted",
                                   "-fbuiltin",
                                   "-fno-builtin",
                                   "-fno-builtin-memcpy",
                                   "-ftemplate-depth=99",
                                   "-fconstexpr-depth=99",
                                   "-fconstexpr-steps=99",
                                   "-fbracket-depth=99",
                                   "-O0",
                                   "-Ofast",
                                   "-mavx512f",
                                   "-mno-sse4.2",
                                   "-march=native",
                                   "-mcpu=native",
                                   "-m32",
                                   "-m64",
                                   "-mabi=x",
                                   "-mfpu=neon",
                                   "-mfloat-abi=hard",
                                   "-mthumb",
                                   "-mno-thumb",
                                   "-fopenmp",
                                   "-fopenmp=libomp",
                                   "-fno-openmp",
                                   "-fopenmp-version=51",
                                   "-fopenmp-simd",
                                   "-fno-openmp-simd",
                                   "-pthread",
                                   "-fPIC",
                                   "-fno-PIC",
                                   "-fpic",
                                   "-fno-pic",
                                   "-fPIE",
                                   "-fno-PIE",
                                   "-fpie",
                                   "-fno-pie",
                                   "-ffast-math",
                                   "-fno-fast-math",
                                   "-ffinite-math-only",
                                   "-fno-finite-math-only",
                                   "-Wall",
                                   "-Wno-foo",
                                   "-pedantic",
                                   "-pedantic-errors",
                                   "-w",
                                   "--driver-mode=g++",
                                   "--driver-mode=gcc",
                                   "--target=armv8.1m.main-none-eabi"}) {
        CAPTURE(flag);
        auto const [kept, dropped] = filter({flag});
        CHECK(kept == Flags{flag});
        CHECK(dropped == Flags{});
    }
    for (std::string const flag : {"-I", "-isystem", "-iquote", "-idirafter", "-isystem-after", "-cxx-isystem",
                                   "-stdlib++-isystem", "-iprefix", "-iwithprefix", "-iwithprefixbefore", "-iframework",
                                   "-imacros", "-working-directory", "-isysroot", "-D", "-U", "-arch"}) {
        CAPTURE(flag);
        auto const [kept, dropped] = filter({flag, "arm64"});
        CHECK(kept == Flags{flag, "arm64"});
        CHECK(dropped == Flags{});
    }
}

TEST_CASE("A target cannot name a path") {
    // the driver would read flags from the configuration file `<target>.cfg` there
    for (std::string const target : {"x86_64-a/evil-linux-gnu", "./evil", "../evil", "/tmp/evil", "a\\evil", "a b"}) {
        checkDropped({"--target=" + target}, {"--target=" + target});
        checkDropped({"-target", target}, {"-target " + target});
        checkDropped({"--target", target}, {"--target", target}); // not a flag of Clang
        checkDropped({"-arch", target}, {"-arch " + target});
        checkDropped({"--gcc-triple=" + target}, {"--gcc-triple=" + target});
    }
}

TEST_CASE("A target cannot be a GPU, in any spelling") {
    // the driver would run a program to detect it
    for (std::string const target : {"amdgcn-amd-amdhsa", "amdhsa-amd-amdgcn", "nvptx64-nvidia-cuda", "cuda-nvptx64",
                                     "spirv64-unknown-unknown", "unknown-spirv64"})
        checkDropped({"--target=" + target}, {"--target=" + target});
    checkDropped({"-arch", "amdgcn"}, {"-arch amdgcn"});

    // the language follows from the name of the file
    CHECK(filter({"-mcpu=native"}, "a.hip").dropped == Flags{"-mcpu=native"});
    CHECK(filter({"-march=native"}, "a.cu").dropped == Flags{"-march=native"});
    CHECK(filter({"-march=x86-64-v3"}, "a.cu").kept == Flags{"-march=x86-64-v3"});
}

TEST_CASE("C++ is the language of files whose name does not tell") {
    auto const preferred = [](Flags const &flags, std::string const &file) {
        Flags commandLine{"clang"};
        commandLine.insert(commandLine.end(), flags.begin(), flags.end());
        return csa::preferCxx(commandLine, file);
    };
    CHECK(preferred({}, "a.h") == Flags{"clang", "-x", "c++-header"});
    CHECK(preferred({}, "a.inl") == Flags{"clang", "-x", "c++-header"});
    CHECK(preferred({}, "dir.c/header") == Flags{"clang", "-x", "c++-header"});
    CHECK(preferred({"-x", "c"}, "a.h") == Flags{"clang", "-x", "c++-header", "-x", "c"}); // the last one counts
    CHECK(preferred({"--driver-mode=cl"}, "a.h") == Flags{"clang", "/TP", "--driver-mode=cl"});
    for (std::string const file : {"a.c", "a.cpp", "a.hpp", "a.cppm", "a.hip"})
        CHECK(preferred({"-g"}, file) == Flags{"clang", "-g"});
}

TEST_CASE("A language that Clang guessed from the name of a similar file is removed") {
    Flags const derived{"clang", "-DX", "-x", "c-header", "-std=c++23", "--", "a.h"};
    Flags const without{"clang", "-DX", "-std=c++23", "--", "a.h"};
    CHECK(csa::withoutGuessedLanguage(derived, "b.h", {"cc", "-DX", "b.h"}) == without);
    // not a guess
    CHECK(csa::withoutGuessedLanguage(derived, "b.h", {"cc", "-xc", "b.h"}) == derived);
    CHECK(csa::withoutGuessedLanguage(derived, "b.c", {"cc", "-DX", "b.c"}) == derived);
}

TEST_CASE("Only one architecture of a universal binary is used") {
    auto const [kept, dropped] = filter({"-arch", "x86_64", "-arch", "arm64"});
    CHECK(kept == Flags{"-arch", "x86_64"});
    CHECK(dropped == Flags{"-arch arm64"});
}

TEST_CASE("Flags that cannot matter are dropped without a word") {
    checkDropped({"-c", "-o", "a.o", "-fsyntax-only", "a.cpp"}, {});
    checkDropped({"-g", "-g3", "-ggdb", "-gdwarf-4", "-gsplit-dwarf", "-flto", "-flto=thin", "-fvisibility=hidden",
                  "-fvisibility-inlines-hidden", "-ffunction-sections", "-fdata-sections", "-mtune=native",
                  "-fno-omit-frame-pointer", "-pipe", "-fdiagnostics-color=always", "-Llib", "-lm", "-Wl,-s"},
                 {});
    checkDropped({"--", "/src/a.cpp"}, {}); // how Clang ends a command that it derives from that of another file
}

TEST_CASE("Other flags are dropped with their value") {
    checkDropped({"--offload-arch=native"}, {"--offload-arch=native"});
    checkDropped({"--offload-arch-tool=./tool.sh"}, {"--offload-arch-tool=./tool.sh"});
    checkDropped({"-B", "bin"}, {"-B bin"});
    checkDropped({"-MJ", "out.json"}, {"-MJ out.json"});
    checkDropped({"--serialize-diagnostics", "out"}, {"--serialize-diagnostics out"});
    checkDropped({"-Wp,-MD,out"}, {"-Wp,-MD,out"});
    checkDropped({"-Xclang", "-load"}, {"-Xclang -load"});
    checkDropped({"-fplugin=x.so"}, {"-fplugin=x.so"});
    checkDropped({"-mllvm", "-load=x.so"}, {"-mllvm -load=x.so"});
    checkDropped({"--config=x.cfg"}, {"--config=x.cfg"});
    checkDropped({"-x", "hip"}, {"-x hip"});
    checkDropped({"--target=amdgcn-amd-amdhsa"}, {"--target=amdgcn-amd-amdhsa"});
    checkDropped({"--driver-mode=cl"}, {"--driver-mode=cl"});
    checkDropped({"-fsanitize=address,cfi"}, {"-fsanitize=address,cfi"}); // cfi needs other flags
    checkDropped({"-ivfsoverlay", "x.yaml"}, {"-ivfsoverlay x.yaml"});    // has no effect in a tool
    checkDropped({"-include", ""}, {"-include "});
    checkDropped({"-I"}, {"-I"}); // without its value
    checkDropped({"-cc1"}, {"-cc1"});
    checkDropped({"-fsome-future-flag=x"}, {"-fsome-future-flag=x"});
    checkDropped({"@flags.rsp"}, {"@flags.rsp"});
    checkDropped({"other.cpp"}, {"other.cpp"});
    checkDropped({"--", "other.cpp"}, {"-- other.cpp"});
}

TEST_CASE("An allowed flag cannot smuggle in another one") {
    checkDropped({"--warn-=p,-MD,out"}, {"--warn-=p,-MD,out"}); // an alias of -W: would be written as -Wp,-MD,out
    checkDropped({"-isystem", "--"}, {"-isystem --"});          // the flags that are added go before the first `--`
    checkDropped({"-Xclang", "-include", "-Xclang", "-load"}, {"-Xclang -include", "-Xclang -load"});

    // a value that looks like a flag stays a value
    CHECK(filter({"-I", "-fplugin=x.so"}).kept == Flags{"-I", "-fplugin=x.so"});
    // an empty value does not swallow the next flag
    CHECK(filter({"-I", "", "-imacros", "-fplugin=x.so"}).kept == Flags{"-I", "", "-imacros", "-fplugin=x.so"});
}
