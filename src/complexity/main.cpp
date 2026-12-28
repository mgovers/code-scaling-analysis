// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// csa-complexity: estimate the (pre-optimization) algorithmic complexity of functions from the Clang AST.
// See analysis.cppm for the cost model. Exit status: 0 if every file was analyzed, also with compile errors; 1 if one
// was not, or an error stopped the tool, such as a full disk; 2 for invalid options.

#include "clang/Tooling/CommonOptionsParser.h"
#include "clang/Tooling/CompilationDatabase.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/JSON.h"
#include "llvm/Support/raw_ostream.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <expected>
#include <format>
#include <print>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

import csa.polynomial;
import csa.analysis;

using namespace clang;

namespace {

llvm::cl::OptionCategory category("csa-complexity options");
llvm::cl::opt<bool> json("json", llvm::cl::desc("Emit JSON instead of text"), llvm::cl::cat(category));
llvm::cl::opt<std::string> pathFilter("path-filter",
                                      llvm::cl::desc("Also analyze functions defined in files whose path contains this "
                                                     "substring (default: only the main file)"),
                                      llvm::cl::cat(category));
llvm::cl::list<std::string> partitioned(
    "partitioned", llvm::cl::ZeroOrMore, llvm::cl::value_desc("substring"),
    llvm::cl::desc("Treat loops whose bound/range text contains <substring> as walking a partition: the sizes sum "
                   "to total(<bound>) over the enclosing loop instead of multiplying (repeatable)"),
    llvm::cl::cat(category));
llvm::cl::list<std::string> bound(
    "bound", llvm::cl::ZeroOrMore, llvm::cl::value_desc("pattern=expression"),
    llvm::cl::desc("Rewrite the results with a fact the code does not show: replace the symbol (or product of symbols) "
                   "<pattern>, as printed in the results, by <expression>, e.g. 'total(row_indptr_[...])=nnz'. "
                   "Applied in the given order (repeatable)"),
    llvm::cl::cat(category));
llvm::cl::opt<bool> hideDiagnostics("hide-diagnostics", llvm::cl::desc("Hide compiler diagnostics"),
                                    llvm::cl::cat(category));
llvm::cl::opt<bool> trustCompileFlags(
    "trust-compile-flags",
    llvm::cl::desc(
        "Pass on every flag of the compilation database, instead of only those that affect parsing. A flag can "
        "make Clang run a program or overwrite a file: only use this for code that you would also build. "
        "Flags after `--` are always passed on"),
    llvm::cl::cat(category));

// The text with `escape(code point)` for each control character: U+0000 to U+001F and U+007F to U+009F. These could
// change what the terminal shows.
std::string escapeControls(std::string_view s, auto const &escape) {
    std::string o;
    bool afterC2 = false; // in UTF-8, the control characters U+0080 to U+009F are C2 and a byte from 80 to 9F
    for (char const c : s) {
        auto const byte = static_cast<unsigned char>(c);
        if (afterC2 && byte >= 0x80 && byte < 0xa0) {
            o.pop_back();
            o += escape(byte);
        } else if (byte < 0x20 || byte == 0x7f) {
            o += escape(byte);
        } else {
            o += c;
        }
        afterC2 = byte == 0xc2;
    }
    return o;
}

// JSON only requires the escapes below U+0020, but its output can also end up in a terminal. It has to be UTF-8, which
// the name of a file need not be: U+FFFD replaces what is not.
std::string jsonEscape(std::string_view s) {
    std::string quoted;
    for (char const c : llvm::json::isUTF8(s) ? std::string{s} : llvm::json::fixUTF8(s)) {
        if (c == '"' || c == '\\')
            quoted += '\\';
        quoted += c;
    }
    return escapeControls(quoted, [](unsigned char code) { return std::format("\\u{:04x}", code); });
}

// The terms in `O(...)`: a list of terms, each of which is a list of factors. A constant is one term without factors.
std::string jsonTerms(csa::Result const &result) {
    std::string terms;
    for (auto const &term : result.terms) {
        std::string factors;
        for (auto const &[symbol, exponent] : term) {
            std::string const place =
                symbol.place() ? std::format("\"{}\"", jsonEscape(result.places.at(*symbol.place()))) : "null";
            factors += std::format(R"({}{{"symbol": "{}", "kind": "{}", "log": {}, "exponent": {}, "place": {}}})",
                                   factors.empty() ? "" : ", ", jsonEscape(symbol.withoutLogarithm().text()),
                                   csa::kindName(symbol.kind()), symbol.isLog(), exponent, place);
        }
        terms += std::format("{}[{}]", terms.empty() ? "" : ", ", factors);
    }
    return std::format("[{}]", terms);
}

std::string jsonList(auto const &strings) {
    std::string o = "[";
    for (auto const &s : strings)
        o += (o.size() > 1 ? ", \"" : "\"") + jsonEscape(s) + "\"";
    return o + "]";
}

// Text from the analyzed code, or the name of one of its files, for the terminal. Like LLVM's `write_escaped`, but
// letters that are not ASCII stay as they are.
std::string terminalEscape(std::string_view s) {
    return escapeControls(
        s, [](unsigned char code) { return std::format("{}\\{:03o}", code < 0x80 ? "" : "\\302", code); });
}

// the first few names; the JSON output has all of them
std::string shortList(std::set<std::string> const &names) {
    std::size_t const shown = names.size() > 4 ? 3 : names.size();
    std::string o;
    for (auto const &name : names | std::views::take(shown))
        o += (o.empty() ? "" : ", ") + name;
    return shown < names.size() ? o + " and " + std::to_string(names.size() - shown) + " more" : o;
}

struct Input {
    tooling::CommonOptionsParser parser;
    csa::Options options;
};

// what the user asks for, or the exit status after a message about what is wrong with it
std::expected<Input, int> readInput(int argc, char const **argv) {
    // Flags after `--` replace the compilation database. The user typed them, like the command itself, so nothing is
    // gained by dropping any. But if they do not compile anything (`-E`, `-x nonsense`), the parser below silently
    // searches the analyzed code for a database instead, which must not be trusted: so read them here first, like it
    // does.
    bool const typedFlags = std::ranges::contains(argv, argv + argc, std::string_view("--"));
    if (typedFlags) {
        int count = argc; // the parser needs argc as it is
        std::string error;
        if (!tooling::FixedCompilationDatabase::loadFromCommandLine(count, argv, error)) {
            llvm::errs() << "csa-complexity: the compiler flags after -- do not compile a file\n" << error;
            return std::unexpected{2};
        }
    }
    auto parser = tooling::CommonOptionsParser::create(argc, argv, category);
    if (!parser) {
        llvm::errs() << parser.takeError();
        return std::unexpected{2};
    }
    csa::Options options{.pathFilter = pathFilter.getValue(),
                         .partitioned = {partitioned.begin(), partitioned.end()},
                         .bounds = {},
                         .trustCompileFlags = trustCompileFlags || typedFlags};
    for (auto const &text : bound) {
        auto parsed = csa::parseBound(text);
        if (!parsed) {
            llvm::errs() << "--bound: " << parsed.error() << "\n";
            return std::unexpected{2};
        }
        options.bounds.push_back(std::move(*parsed));
    }
    return Input{.parser = std::move(*parser), .options = std::move(options)};
}

// the names come from the analyzed code: escaped, so that they cannot control the terminal
void printWarnings(csa::Analysis const &analysis) {
    if (!analysis.droppedFlags.empty()) {
        llvm::errs() << "csa-complexity: ignored compiler flags (--trust-compile-flags passes them on):";
        for (auto const &flag : analysis.droppedFlags)
            llvm::errs().write_escaped(" " + flag);
        llvm::errs() << "\n";
    }
    for (auto const &path : analysis.notAnalyzed)
        llvm::errs().write_escaped("csa-complexity: not analyzed: " + path) << "\n";
    for (auto const &path : analysis.compileErrors)
        llvm::errs().write_escaped("csa-complexity: compile errors, so results can be missing: " + path) << "\n";
}

using csa::bigO, csa::complexityClass, csa::toString;

std::string jsonEntry(csa::Result const &r, bool allCodeAnalyzed) {
    return std::format(
        R"({{"function": "{}", "file": "{}", "line": {}, "cost": "{}", "big_o": "{}", "class": "{}", "recursive": {}, )"
        R"("incomplete": {}, "unknown": {}, "not_counted": {}, "source": "{}", "parameters": "{}", "terms": {}, )"
        R"("all_code_analyzed": {}}})",
        jsonEscape(r.name), jsonEscape(r.file), r.line, jsonEscape(toString(r.cost)), jsonEscape(bigO(r.cost)),
        complexityClass(r.cost), r.recursive, r.isIncomplete(), jsonList(csa::placeholders(r.cost)),
        jsonList(r.notCounted), jsonEscape(r.source), jsonEscape(r.parameters), jsonTerms(r), allCodeAnalyzed);
}

void printJson(csa::Analysis const &analysis) {
    // of the whole run, because a file with a problem may have no entry of its own
    bool const allCodeAnalyzed = analysis.notAnalyzed.empty() && analysis.compileErrors.empty();
    std::print("[");
    for (std::string_view separator = "\n"; auto const &r : analysis.results) {
        std::print("{}  {}", separator, jsonEntry(r, allCodeAnalyzed));
        separator = ",\n";
    }
    std::print("\n]\n");
}

void printText(std::vector<csa::Result> const &results) {
    for (auto const &r : results) {
        std::print("{}:{}: {}\n    cost  = {}\n    class = {}{} {}{}\n", terminalEscape(r.file), r.line,
                   terminalEscape(r.name), terminalEscape(toString(r.cost)), r.isIncomplete() ? "at least " : "",
                   complexityClass(r.cost), terminalEscape(bigO(r.cost)), r.recursive ? " (recursive)" : "");
        if (!r.notCounted.empty())
            std::println("    not counted = {}", terminalEscape(shortList(r.notCounted)));
    }
}

int run(int argc, char const **argv) {
    auto input = readInput(argc, argv);
    if (!input)
        return input.error();
    auto const analysis = csa::analyze(input->parser.getCompilations(), input->parser.getSourcePathList(),
                                       input->options, hideDiagnostics);
    printWarnings(analysis);
    if (json)
        printJson(analysis);
    else
        printText(analysis.results);
    // what is still in the buffer can fail to be written as well, and nothing reports that at the end of the program
    if (std::fflush(stdout) != 0 || std::ferror(stdout) != 0) {
        llvm::errs() << "csa-complexity: the results could not be written\n";
        return 1;
    }
    return analysis.notAnalyzed.empty() ? 0 : 1;
}

} // namespace

int main(int argc, char const **argv) {
    try {
        return run(argc, argv);
    } catch (std::exception const &error) { // such as too little memory
        llvm::errs() << "csa-complexity: stopped by an error: ";
        llvm::errs().write_escaped(error.what()) << "\n";
        return 1;
    }
}
