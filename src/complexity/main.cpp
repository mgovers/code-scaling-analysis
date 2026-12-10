// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// csa-complexity: estimate the (pre-optimization) algorithmic complexity of functions from the Clang AST.
// See analysis.cppm for the cost model.

#include "clang/Basic/Diagnostic.h"
#include "clang/Tooling/CommonOptionsParser.h"
#include "clang/Tooling/Tooling.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/raw_ostream.h"

#include <algorithm>
#include <string>
#include <tuple>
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
llvm::cl::opt<bool> hideDiagnostics("hide-diagnostics", llvm::cl::desc("Hide compiler diagnostics"),
                                    llvm::cl::cat(category));

std::string jsonEscape(std::string const &s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\')
            o += '\\';
        o += c;
    }
    return o;
}

} // namespace

int main(int argc, char const **argv) {
    auto parser = tooling::CommonOptionsParser::create(argc, argv, category);
    if (!parser) {
        llvm::errs() << parser.takeError();
        return 2;
    }
    tooling::ClangTool tool(parser->getCompilations(), parser->getSourcePathList());
    tool.appendArgumentsAdjuster(tooling::getInsertArgumentAdjuster(
        {"-fsyntax-only", "-resource-dir", CSA_CLANG_RESOURCE_DIR, "-ferror-limit=0"},
        tooling::ArgumentInsertPosition::END));
    IgnoringDiagConsumer ignore;
    if (hideDiagnostics)
        tool.setDiagnosticConsumer(&ignore);

    csa::Options options{.pathFilter = pathFilter};
    std::vector<csa::Result> results;
    tool.run(csa::makeFactory(options, results).get()); // return code ignored: input may not compile yet

    using csa::bigO, csa::complexityClass, csa::toString;
    std::ranges::sort(results, [](csa::Result const &a, csa::Result const &b) {
        return std::tie(a.file, a.line) < std::tie(b.file, b.line);
    });
    if (json) {
        llvm::outs() << "[\n";
        for (size_t i = 0; i < results.size(); ++i) {
            auto const &r = results[i];
            llvm::outs() << "  {\"function\": \"" << jsonEscape(r.name) << "\", \"file\": \"" << jsonEscape(r.file)
                         << "\", \"line\": " << r.line << ", \"cost\": \"" << jsonEscape(toString(r.cost))
                         << "\", \"big_o\": \"" << jsonEscape(bigO(r.cost)) << "\", \"class\": \""
                         << complexityClass(r.cost) << "\", \"recursive\": " << (r.recursive ? "true" : "false") << "}"
                         << (i + 1 < results.size() ? "," : "") << "\n";
        }
        llvm::outs() << "]\n";
    } else {
        for (auto const &r : results)
            llvm::outs() << r.file << ":" << r.line << ": " << r.name << "\n    cost  = " << toString(r.cost)
                         << "\n    class = " << complexityClass(r.cost) << " " << bigO(r.cost)
                         << (r.recursive ? " (recursive)" : "") << "\n";
    }
    return 0;
}
