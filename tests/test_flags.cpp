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

Filtered filter(Flags const &flags) {
    Flags commandLine{"/untrusted/bin/clang++"};
    commandLine.insert(commandLine.end(), flags.begin(), flags.end());
    Filtered result;
    auto const allowed = csa::allowedFlags(commandLine, "src/a.cpp", "/trusted/clang++", result.dropped);
    REQUIRE(allowed.size() >= 3);
    CHECK(allowed.front() == "/trusted/clang++");
    CHECK(Flags(allowed.end() - 2, allowed.end()) == Flags{"--", "src/a.cpp"});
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

TEST_CASE("Flags that replace the output are dropped without a word") {
    checkDropped({"-c", "-o", "a.o", "-fsyntax-only", "a.cpp"}, {});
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
    checkDropped({"-cc1"}, {"-cc1"});
    checkDropped({"-fsome-future-flag=x"}, {"-fsome-future-flag=x"});
    checkDropped({"@flags.rsp"}, {"@flags.rsp"});
    checkDropped({"other.cpp"}, {"other.cpp"});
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
