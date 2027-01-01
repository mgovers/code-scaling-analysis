// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Runs the analysis on every tests/cases/<name>/<name>.cpp and verifies its expectation lines:
//
//   // CHECK: <function> O(...)   the analysis gives this answer
//   // XFAIL: <function> O(...)   the correct answer, which the analysis does not give yet (a known gap). The test
//                                 fails as soon as it does, so that the fix turns the line into a CHECK.
//   // ACCIDENTAL: <function> O(...)   like CHECK, but the answer is only right because two errors of the analysis
//                                      cancel out. A comment above it says which. If one of them is repaired, the
//                                      test fails; CONTRIBUTING.md says what to do then.
//
// Instead of `O(...)`, `absent` expects that the function is not reported at all. In all other cases a function that is
// not reported is a failure, also for XFAIL. A function name stands for all its overloads and template instantiations
// (`f` matches `f<int>` and `f<long>`), and the expectation must hold for each of them. When instantiations differ,
// name them as the results do: `f<int>`. `@<line>` in a symbol is normalized to `@N`. Terms and factors of an expected
// `O(...)` may be written in any order.
//
// After `O(...)`, `complete` expects that the result covers everything that the function does, and `incomplete` that it
// says it does not (see csa::Result::isIncomplete).
//
// `// OPTION: partitioned=<substring>` passes a partition hint to the analysis, `// OPTION:
// bound=<pattern>=<expression>` a bound hint (in order, like `--bound`), and `// OPTION: source=<file>` analyzes
// another file of the case directory together with the main one. `// OPTION: std=<version>` is for another version of
// C++ than c++23, and can be repeated: the expectations have to hold for each. Functions without an expectation line
// are ignored.
//
// A case has to compile, because the analysis can miss code with errors. Those that must not are in `doNotCompile`.

#include <doctest/doctest.h>

#include "clang/Tooling/CompilationDatabase.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

import csa.polynomial;
import csa.analysis;

namespace {
namespace fs = std::filesystem;

// the cases with compile errors on purpose
std::set<std::string> const doNotCompile{"broken"};

struct Expectation {
    std::string function;
    std::optional<std::string> bigO; // empty: the function must not be reported
    bool xfail = false;
    bool accidental = false;                       // right only because two errors cancel out
    std::optional<bool> incomplete = std::nullopt; // if it matters
};

// the form in which csa::bigO prints `bigO`, so that the order of terms and factors in a test case does not matter
std::string canonical(std::string const &bigO) {
    auto const poly = csa::parsePoly(std::string_view(bigO).substr(2, bigO.size() - 3));
    REQUIRE_MESSAGE(poly.has_value(), bigO << ": " << poly.error_or(""));
    return csa::bigO(*poly);
}

// the expectation on a source line, if it is one
std::optional<Expectation> parseExpectation(std::string const &line) {
    static std::regex const expectation{
        R"(^// (CHECK|XFAIL|ACCIDENTAL): (.+?) (O\(.*\)|absent)( complete| incomplete)?\s*$)"};
    std::smatch m;
    if (!std::regex_match(line, m, expectation))
        return std::nullopt;
    Expectation result{
        .function = m[2], .bigO = std::nullopt, .xfail = m[1] == "XFAIL", .accidental = m[1] == "ACCIDENTAL"};
    if (m[3] != "absent")
        result.bigO = canonical(m[3]);
    if (m[4].matched)
        result.incomplete = m[4] == " incomplete";
    return result;
}

// why `results` do not meet the expectation, or nothing if they do
std::optional<std::string> verify(Expectation const &expected, std::vector<csa::Result> const &results) {
    static std::regex const lineNumber{"@[0-9]+"};
    std::vector<std::string> got;
    std::string analyzed;
    for (auto const &r : results)
        if (r.name == expected.function || r.name.starts_with(expected.function + "<")) {
            got.push_back(std::regex_replace(csa::bigO(r.cost), lineNumber, "@N"));
            if (expected.incomplete)
                got.back() += r.isIncomplete() ? " incomplete" : " complete";
            analyzed += (analyzed.empty() ? "" : ", ") + got.back();
            if (r.name != expected.function)
                analyzed += " for " + r.name;
        }

    std::string const hint =
        expected.accidental ? "; the old result was right by accident, see the comment above its line" : "";
    if (expected.bigO && got.empty())
        return expected.function + " is not reported" + hint;

    // for every overload and instantiation: one right answer must not hide a wrong one, nor count as a closed gap
    std::string answer = expected.bigO.value_or("absent");
    if (expected.incomplete)
        answer += *expected.incomplete ? " incomplete" : " complete";
    bool const met = std::ranges::all_of(got, [&](std::string const &g) { return expected.bigO && g == answer; });
    if (expected.xfail) {
        if (met)
            return expected.function + " now gives " + answer + ": turn its XFAIL into a CHECK";
        return std::nullopt;
    }
    if (met)
        return std::nullopt;
    return expected.function + ": expected " + answer + ", analyzed " + analyzed + hint;
}

std::vector<std::string> linesOf(fs::path const &file) {
    std::ifstream in{file};
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);)
        lines.push_back(line);
    return lines;
}

csa::Options parseOptions(fs::path const &file) {
    std::regex const partitioned{R"(^// OPTION: partitioned=(\S+)\s*$)"};
    std::regex const bound{R"(^// OPTION: bound=(.+?)\s*$)"};
    csa::Options options;
    for (auto const &line : linesOf(file)) {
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

// Whether `line` seems to contain an expectation that is not checked: a formatter may join comment lines into running
// text, or split them, and a mark may be misspelled.
bool hidesExpectation(std::string const &line) {
    static std::regex const marker{"(CHECK|XFAIL|ACCIDENTAL):"};
    static std::regex const anyMark{R"(^\s*// [A-Z]+: .+ (O\(.*\)|absent)( complete| incomplete)?\s*$)"};
    auto const count = std::distance(std::sregex_iterator(line.begin(), line.end(), marker), std::sregex_iterator());
    return count > 1 || (!parseExpectation(line) && (count == 1 || std::regex_match(line, anyMark)));
}

// all files of a case, since an expectation outside the main one is not read
void checkNoHiddenExpectations(fs::path const &main) {
    for (auto const &entry : fs::directory_iterator(main.parent_path())) {
        for (auto const &line : linesOf(entry.path())) {
            bool const hidden = hidesExpectation(line) || (entry.path() != main && parseExpectation(line));
            CHECK_MESSAGE(!hidden, entry.path().filename().string() << ": not read as an expectation: " << line);
        }
    }
}

std::vector<Expectation> parseExpectations(fs::path const &file) {
    std::vector<Expectation> expected;
    for (auto const &line : linesOf(file))
        if (auto e = parseExpectation(line))
            expected.push_back(std::move(*e));
    return expected;
}

// the versions of C++ of a case: those named by `// OPTION: std=<version>`, or c++23
std::vector<std::string> languageVersions(fs::path const &file) {
    std::regex const version{R"(^// OPTION: std=(\S+)\s*$)"};
    std::vector<std::string> versions;
    for (auto const &line : linesOf(file))
        if (std::smatch m; std::regex_match(line, m, version))
            versions.push_back(m[1]);
    return versions.empty() ? std::vector<std::string>{"c++23"} : versions;
}

// the files of a case: the main one and those named by `// OPTION: source=<file>`
std::vector<std::string> sourceFiles(fs::path const &file) {
    std::regex const source{R"(^// OPTION: source=(\S+)\s*$)"};
    std::vector<std::string> sources{file.string()};
    for (auto const &line : linesOf(file))
        if (std::smatch m; std::regex_match(line, m, source)) {
            auto const other = file.parent_path() / m[1].str();
            REQUIRE_MESSAGE(fs::exists(other), other.string() << " does not exist");
            sources.push_back(other.string());
        }
    return sources;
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

TEST_CASE("Expectation lines") {
    auto const check = parseExpectation("// CHECK: ex::f O(m + log(count(v))*count(v))");
    REQUIRE(check.has_value());
    CHECK(check->function == "ex::f");
    CHECK(check->bigO == "O(count(v)*log(count(v)) + m)");
    CHECK_FALSE(check->xfail);

    auto const xfail = parseExpectation("// XFAIL: ex::f O(n)");
    REQUIRE(xfail.has_value());
    CHECK(xfail->xfail);
    CHECK(xfail->bigO == "O(n)");

    auto const accidental = parseExpectation("// ACCIDENTAL: ex::f O(n) complete");
    REQUIRE(accidental.has_value());
    CHECK(accidental->accidental);
    CHECK_FALSE(accidental->xfail);
    CHECK(accidental->bigO == "O(n)");
    CHECK(accidental->incomplete == false);

    auto const instantiation = parseExpectation("// CHECK: ex::f<int, 3> O(n)");
    REQUIRE(instantiation.has_value());
    CHECK(instantiation->function == "ex::f<int, 3>");

    auto const absent = parseExpectation("// XFAIL: ex::S::f absent");
    REQUIRE(absent.has_value());
    CHECK_FALSE(absent->bigO.has_value());

    CHECK_FALSE(check->incomplete.has_value());
    CHECK(parseExpectation("// CHECK: ex::f O(n) complete")->incomplete == false);
    CHECK(parseExpectation("// CHECK: ex::f O(n) incomplete")->incomplete == true);

    CHECK_FALSE(parseExpectation("// an ordinary comment").has_value());

    // what a formatter can make of expectation lines must not pass unnoticed
    CHECK_FALSE(hidesExpectation("// CHECK: ex::f O(n)"));
    CHECK_FALSE(hidesExpectation("// an ordinary comment"));
    CHECK(hidesExpectation("// some text. CHECK: ex::f O(n)"));
    CHECK(hidesExpectation("// CHECK: ex::f O(n) CHECK: ex::g O(n)"));
    CHECK(hidesExpectation("// CHECK: ex::f O(n) XFAIL: ex::g O(n)"));
    CHECK(hidesExpectation("// CHECK: ex::f O(n +"));
    CHECK(hidesExpectation("    // XFAIL: ex::f O(n)"));
    CHECK(hidesExpectation("/* CHECK: ex::f O(n) */"));
    CHECK_FALSE(hidesExpectation("// ACCIDENTAL: ex::f O(n)"));
    CHECK(hidesExpectation("// ACCIDENTAL: ex::f O(n +"));
    CHECK(hidesExpectation("// CHECK: ex::f O(n) ACCIDENTAL: ex::g O(n)"));

    // nor must a misspelled mark
    CHECK(hidesExpectation("// CHEKC: ex::f O(n)"));
    CHECK(hidesExpectation("// ACIDENTAL: ex::f O(n) complete"));
    CHECK(hidesExpectation("// XFIAL: ex::f absent"));
    CHECK_FALSE(hidesExpectation("// OPTION: bound=ex::f=n"));
    CHECK_FALSE(hidesExpectation("// NOTE: this takes O(n) steps"));
}

TEST_CASE("Verification of expectations") {
    auto const result = [](std::string const &name, std::string const &symbol) {
        csa::Result made;
        made.name = name;
        made.line = 1;
        made.cost = csa::Poly::symbol(symbol);
        return made;
    };
    std::vector<csa::Result> const results{result("ex::f<int>", "n"),        result("ex::overloaded", "n"),
                                           result("ex::overloaded", "m"),    result("ex::differs<int>", "n"),
                                           result("ex::differs<long>", "m"), result("ex::same<int>", "n"),
                                           result("ex::same<long>", "n"),    result("ex::foo", "m")};
    auto const failure = [&](std::string const &line) {
        auto const expected = parseExpectation(line);
        REQUIRE(expected.has_value());
        return verify(*expected, results).value_or("");
    };

    CHECK(failure("// CHECK: ex::f O(n)") == "");
    CHECK(failure("// CHECK: ex::f O(m)") == "ex::f: expected O(m), analyzed O(n) for ex::f<int>");
    CHECK(failure("// CHECK: ex::g O(n)") == "ex::g is not reported");
    CHECK(failure("// XFAIL: ex::f O(m)") == "");
    CHECK(failure("// XFAIL: ex::f O(n)") == "ex::f now gives O(n): turn its XFAIL into a CHECK");
    CHECK(failure("// XFAIL: ex::g O(n)") == "ex::g is not reported");
    CHECK(failure("// CHECK: ex::f O(n) complete") == "");
    CHECK(failure("// CHECK: ex::f O(n) incomplete") ==
          "ex::f: expected O(n) incomplete, analyzed O(n) complete for ex::f<int>");
    CHECK(failure("// CHECK: ex::g absent") == "");
    CHECK(failure("// CHECK: ex::f absent") == "ex::f: expected absent, analyzed O(n) for ex::f<int>");
    CHECK(failure("// XFAIL: ex::f absent") == "");
    CHECK(failure("// XFAIL: ex::g absent") == "ex::g now gives absent: turn its XFAIL into a CHECK");

    std::string const byAccident = "; the old result was right by accident, see the comment above its line";
    CHECK(failure("// ACCIDENTAL: ex::f O(n)") == "");
    CHECK(failure("// ACCIDENTAL: ex::f O(m)") == "ex::f: expected O(m), analyzed O(n) for ex::f<int>" + byAccident);
    CHECK(failure("// ACCIDENTAL: ex::f O(n) complete") == "");
    CHECK(failure("// ACCIDENTAL: ex::f O(n) incomplete") ==
          "ex::f: expected O(n) incomplete, analyzed O(n) complete for ex::f<int>" + byAccident);
    CHECK(failure("// ACCIDENTAL: ex::g O(n)") == "ex::g is not reported" + byAccident);
    CHECK(failure("// ACCIDENTAL: ex::g absent") == "");
    CHECK(failure("// ACCIDENTAL: ex::f absent") ==
          "ex::f: expected absent, analyzed O(n) for ex::f<int>" + byAccident);
    CHECK(failure("// ACCIDENTAL: ex::overloaded O(n)") ==
          "ex::overloaded: expected O(n), analyzed O(n), O(m)" + byAccident);
    CHECK(failure("// ACCIDENTAL: ex::differs<long> O(m)") == "");

    // `ex::foo` is another function than `ex::f`, checked above
    CHECK(failure("// CHECK: ex::foo O(m)") == "");

    // every overload and instantiation counts, unless one is named
    CHECK(failure("// CHECK: ex::same O(n)") == "");
    CHECK(failure("// XFAIL: ex::same O(n)") == "ex::same now gives O(n): turn its XFAIL into a CHECK");
    CHECK(failure("// CHECK: ex::overloaded O(n)") == "ex::overloaded: expected O(n), analyzed O(n), O(m)");
    CHECK(failure("// XFAIL: ex::overloaded O(n)") == "");
    CHECK(failure("// CHECK: ex::differs O(n)") ==
          "ex::differs: expected O(n), analyzed O(n) for ex::differs<int>, O(m) for ex::differs<long>");
    CHECK(failure("// CHECK: ex::differs<int> O(n)") == "");
    CHECK(failure("// CHECK: ex::differs<long> O(m)") == "");
    CHECK(failure("// XFAIL: ex::differs<long> O(n)") == "");
}

TEST_CASE("Complexity of the test cases") {
    auto const files = testCaseFiles();
    REQUIRE(!files.empty());

    bool hasRun = false;
    for (auto const &file : files) {
        auto const name = file.parent_path().filename().string();
        SUBCASE(name.c_str()) {
            hasRun = true;
            checkNoHiddenExpectations(file);
            auto const expected = parseExpectations(file);
            REQUIRE_MESSAGE(!expected.empty(), name << " has no CHECK, XFAIL or ACCIDENTAL lines");

            for (auto const &version : languageVersions(file)) {
                clang::tooling::FixedCompilationDatabase const compilations(".", {"-std=" + version});
                auto const [results, notAnalyzed, compileErrors, droppedFlags] =
                    csa::analyze(compilations, sourceFiles(file), parseOptions(file), true);
                CHECK(notAnalyzed.empty());
                if (doNotCompile.contains(name))
                    CHECK_MESSAGE(!compileErrors.empty(), name << " compiles: remove it from doNotCompile");
                else
                    for (auto const &path : compileErrors)
                        FAIL_CHECK(path << " has compile errors");
                for (auto const &expectation : expected) {
                    auto const failure = verify(expectation, results);
                    CHECK_MESSAGE(!failure.has_value(), version << ": " << failure.value_or(""));
                }
            }
        }
    }
    if (!hasRun) // doctest itself passes if a filter matches nothing
        FAIL("no case has the name that the filter for subcases asks for");
}
