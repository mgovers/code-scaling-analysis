// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Runs the analysis on every tests/cases/<name>/<name>.cpp and verifies its `// CHECK: <function> O(...)` lines.
// A function name also matches its template instantiations (`f` matches `f<int>`), and `@<line>` in a symbol is
// normalized to `@N`. `// OPTION: partitioned=<substring>` passes a partition hint to the analysis and
// `// OPTION: bound=<pattern>=<expression>` a bound hint (in order, like `--bound`). Functions without a CHECK line are
// ignored. The cases need not compile.

#include <doctest/doctest.h>

#include "clang/Tooling/CompilationDatabase.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <regex>
#include <string>
#include <utility>
#include <vector>

import csa.polynomial;
import csa.analysis;

namespace {
namespace fs = std::filesystem;

struct Expectation {
    std::string function;
    std::string bigO;
};

csa::Options parseOptions(fs::path const &file) {
    std::ifstream in(file);
    std::regex const partitioned{R"(^// OPTION: partitioned=(\S+)\s*$)"};
    std::regex const bound{R"(^// OPTION: bound=(.+?)\s*$)"};
    csa::Options options;
    for (std::string line; std::getline(in, line);) {
        if (std::smatch m; std::regex_match(line, m, partitioned))
            options.partitioned.push_back(m[1]);
        if (std::smatch m; std::regex_match(line, m, bound)) {
            auto parsed = csa::parseBound(m[1].str());
            REQUIRE_MESSAGE(parsed.has_value(), file.filename().string() << ": " << parsed.error_or(""));
            options.bounds.push_back(std::move(*parsed));
        }
    }
    return options;
}

std::vector<Expectation> parseChecks(fs::path const &file) {
    std::ifstream in(file);
    std::regex const check{R"(^// CHECK: (.+?) (O\(.*\))\s*$)"};
    std::vector<Expectation> expected;
    for (std::string line; std::getline(in, line);)
        if (std::smatch m; std::regex_match(line, m, check))
            expected.push_back({m[1], m[2]});
    return expected;
}

std::vector<fs::path> testCaseFiles() {
    std::vector<fs::path> files;
    for (auto const &dir : fs::directory_iterator(CSA_TEST_CASES_DIR))
        if (dir.is_directory())
            files.push_back(dir.path() / (dir.path().filename().string() + ".cpp"));
    std::ranges::sort(files);
    return files;
}
} // namespace

TEST_CASE("Complexity of the test cases") {
    clang::tooling::FixedCompilationDatabase const compilations(".", {"-std=c++23"});

    auto const files = testCaseFiles();
    REQUIRE(!files.empty());

    for (auto const &file : files) {
        auto const name = file.parent_path().filename().string();
        SUBCASE(name.c_str()) {
            auto const expected = parseChecks(file);
            REQUIRE_MESSAGE(!expected.empty(), name << " has no CHECK lines");

            auto const results = csa::analyze(compilations, {file.string()}, parseOptions(file), true);
            for (auto const &[function, bigO] : expected) {
                std::vector<std::string> got;
                for (auto const &r : results)
                    if (r.name == function || r.name.starts_with(function + "<"))
                        got.push_back(std::regex_replace(csa::bigO(r.cost), std::regex{"@[0-9]+"}, "@N"));
                CAPTURE(function);
                CHECK_MESSAGE(std::ranges::find(got, bigO) != got.end(),
                              "expected " << bigO << ", analyzed " << got.size() << " matching function(s)");
            }
        }
    }
}
