// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Clang AST based complexity analysis of the functions in a translation unit.
//
// Model: the cost of a function is a polynomial in symbolic "size" variables.
//  - every operator / statement costs 1
//  - a loop multiplies the cost of its body by a size symbol (e.g. count(values) for a range-for)
//  - a call to a function defined in the translation unit adds the (symbolic) cost of that function
//  - a call to a known standard algorithm / range adaptor is linear (sort: n log n) in its range
//  - a call that is known to be constant is (see csa.library); any other is `unknown(<function>)`
//  - the cost of other library functions is left out, and the result says so
//  - branches are summed (upper bound)
// The input may contain errors: Clang's error recovery still yields an AST that is analyzed as far as possible.
module;

#include "clang/AST/ASTConsumer.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/PrettyPrinter.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendAction.h"
#include "clang/Tooling/ArgumentsAdjusters.h"
#include "clang/Tooling/CompilationDatabase.h"
#include "clang/Tooling/Tooling.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/raw_ostream.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

export module csa.analysis;

import csa.polynomial;
import csa.symbols;
import csa.summary;
import csa.calls;
import csa.cost;
import csa.flags;

using namespace clang;

namespace csa {

export struct Options {
    // also analyze functions defined in files whose path contains this substring (default: only the main file)
    std::string pathFilter;
    // Loops whose bound/range text contains one of these substrings walk a partition, even when that cannot be derived
    // from the code (e.g. the bound is read through an indirection). See the README.
    std::vector<std::string> partitioned;
    // Facts about the input that the code does not show, applied in order to every result: each monomial `pattern`
    // (e.g. `total(row_indptr_[...])`, or a product) is replaced by `bound` wherever it divides a term. See the README.
    std::vector<std::pair<Monomial, Poly>> bounds;
    // Pass on every compiler flag, also those that make Clang run a program or write a file. Only for flags that the
    // user wrote or trusts.
    bool trustCompileFlags = false;
};

export struct Result {
    std::string name;
    std::string source;     // the name as in the source code: the same for all instances of a template
    std::string parameters; // their types
    std::string file;
    unsigned line = 0;
    Poly cost;                   // as printed
    std::vector<Monomial> terms; // Those in `O(...)`. Here, two loops on lines with the same number are not the same.
    std::map<PlaceId, std::string> places; // of the symbols in `terms`: `<file>:<line>:<column>`
    bool recursive = false;
    // The library functions, or descriptions in parentheses, that are not in `cost`, although they may not be constant.
    std::set<std::string> notCounted = {};
    // For the code of a template: whether an instance is reported for the same source file, and shows all of this code
    bool hasInstance = false;

    // Whether the function can cost more than `cost` says: if something in it stands for what is not known, or is left
    // out. A recursion only counts one level.
    [[nodiscard]] bool isIncomplete() const {
        return recursive || !notCounted.empty() || !placeholders(cost).empty() || cost.dependsOn(SizeKind::depth);
    }
};

export struct Analysis {
    std::vector<Result> results;
    std::vector<std::string> notAnalyzed;   // the source files that could not be read or have no usable compile command
    std::vector<std::string> compileErrors; // the source files that do not compile: their results may miss functions
    std::vector<std::string> droppedFlags;  // the compiler flags that were not passed on, sorted and without duplicates
};

namespace {

// all overriders of every virtual method in the translation unit, found through every base they override
class OverriderCollector : public RecursiveASTVisitor<OverriderCollector> {
  public:
    Overriders overriders;

    [[nodiscard]] bool shouldVisitTemplateInstantiations() const { return true; }

    bool VisitCXXRecordDecl(CXXRecordDecl *record) {
        if (record->isThisDeclarationADefinition())
            for (auto const *method : record->methods()) // also a destructor that is not written
                if (method->isVirtual() && !method->isPureVirtual())
                    add(method);
        return true;
    }

  private:
    void add(CXXMethodDecl const *method) {
        std::set<CXXMethodDecl const *> seen;
        auto addBases = [&](this auto &&self, CXXMethodDecl const *m) -> void {
            for (auto const *base : m->overridden_methods())
                if (seen.insert(base->getCanonicalDecl()).second) {
                    overriders[base->getCanonicalDecl()].push_back(method);
                    self(base);
                }
        };
        addBases(method);
    }
};

// Clang names a lambda, or a class without a name, after its place in the code: `(lambda at a.cpp:3:5)`. Without the
// directory, so that two copies of the code have the same names.
class WithoutDirectories final : public PrintingCallbacks {
  public:
    [[nodiscard]] std::string remapPath(StringRef path) const override { return llvm::sys::path::filename(path).str(); }
};

// Whether errors can have left out code. Not for a warning that `-Werror` makes an error: that leaves nothing out. But
// if a warning is fatal, Clang drops all errors after it without a trace, and stops instantiating templates.
bool hasCompileErrors(DiagnosticsEngine const &diagnostics) {
    return diagnostics.hasUncompilableErrorOccurred() || diagnostics.hasFatalErrorOccurred();
}

// Whether the instances of a template can lack a part of its code: a branch of an `if constexpr`, or what is done for
// each element of a pack. Each function returns false, which ends the search, if it finds such code.
class CompleteInInstances : public RecursiveASTVisitor<CompleteInInstances> {
    using Base = RecursiveASTVisitor<CompleteInInstances>;

  public:
    // `fd`: the definition in the template
    static bool check(FunctionDecl const *fd) {
        CompleteInInstances visitor;
        if (!visitor.TraverseDecl(const_cast<FunctionDecl *>(fd)))
            return false;
        // these also run code for the bases and the members of the class
        if (!isa<CXXConstructorDecl, CXXDestructorDecl>(fd) && !fd->isDefaulted())
            return true;
        auto const *owner = dyn_cast<CXXRecordDecl>(fd->getLexicalDeclContext());
        if (auto const *method = dyn_cast<CXXMethodDecl>(fd))
            owner = method->getParent();
        if (!owner)
            return true;
        return std::ranges::all_of(owner->bases(),
                                   [&](auto const &base) { return visitor.TraverseCXXBaseSpecifier(base); }) &&
               std::ranges::all_of(owner->decls(), [&](Decl *member) {
                   auto const *record = dyn_cast<RecordDecl>(member);
                   bool const isPart = isa<FieldDecl>(member) || (record && record->isAnonymousStructOrUnion());
                   return !isPart || visitor.TraverseDecl(member);
               });
    }

    bool VisitIfStmt(IfStmt *statement) { return !statement->isConstexpr(); }
    bool VisitExpr(Expr *expression) { return !expression->containsUnexpandedParameterPack(); }
    bool VisitPackExpansionTypeLoc(PackExpansionTypeLoc) { return false; }
    bool TraverseTemplateArgumentLoc(TemplateArgumentLoc const &argument) {
        return !argument.getArgument().isPackExpansion() && Base::TraverseTemplateArgumentLoc(argument);
    }
    bool TraverseCXXBaseSpecifier(CXXBaseSpecifier const &base) {
        return !base.isPackExpansion() && Base::TraverseCXXBaseSpecifier(base);
    }
    bool TraverseConstructorInitializer(CXXCtorInitializer *initializer) {
        return !initializer->isPackExpansion() && Base::TraverseConstructorInitializer(initializer);
    }
    bool VisitCXXExpansionStmtPattern(CXXExpansionStmtPattern *) { return false; } // `template for`
    bool VisitMSDependentExistsStmt(MSDependentExistsStmt *) { return false; }     // `__if_exists`
};

// Clang only writes the body of a defaulted function if something uses the function.
constexpr char const *unusedDefaulted = "(code of an unused defaulted function)";

// Whether `fd` is defaulted, but it is not known what it runs. Whether it is trivial depends on the instance.
bool lacksDefaultedBody(FunctionDecl const *fd) {
    bool const isTrivial = fd->isTrivial() && !fd->isDependentContext();
    return fd->isDefaulted() && !fd->isDeleted() && !isTrivial && !definition(fd);
}

class Visitor : public RecursiveASTVisitor<Visitor> {
  public:
    Visitor(ASTContext &ctx, CostAnalyzer &an, Options const &opts, std::vector<Result> &results)
        : ctx_(ctx), an_(an), opts_(opts), results_(results) {}
    [[nodiscard]] bool shouldVisitTemplateInstantiations() const { return true; }

    bool VisitFunctionDecl(FunctionDecl *fd) {
        auto const &sm = ctx_.getSourceManager();
        if (!fd->isThisDeclarationADefinition() || fd->isImplicit())
            return true;
        bool const wanted = sm.isInMainFile(fd->getLocation()) ||
                            (!opts_.pathFilter.empty() &&
                             sm.getFilename(sm.getSpellingLoc(fd->getLocation())).contains(opts_.pathFilter));
        if (!wanted)
            return true;
        // a template pattern with instantiations is reported through its instantiations
        if (auto const *ft = fd->getDescribedFunctionTemplate(); ft && !ft->specializations().empty())
            return true;
        Result r;
        r.name = fd->getQualifiedNameAsString();
        if (auto const *args = fd->getTemplateSpecializationArgs()) {
            r.name += '<';
            llvm::raw_string_ostream os(r.name);
            for (unsigned i = 0; i < args->size(); ++i) {
                if (i)
                    os << ", ";
                args->get(i).print(ctx_.getPrintingPolicy(), os, true);
            }
            os << ">";
        }
        r.source = sourceName(fd);
        r.parameters = parameterTypes(fd, ctx_.getPrintingPolicy());
        r.file = sm.getFilename(fd->getLocation()).str();
        r.line = sm.getPresumedLineNumber(fd->getLocation());
        auto const &summary = an_.analyze(fd);
        Poly cost = summary.cost.anonymous();
        r.recursive = summary.recursive;
        r.notCounted = summary.notCounted;
        if (lacksDefaultedBody(fd))
            r.notCounted.insert(unusedDefaulted);
        for (auto const &[pattern, bound] : opts_.bounds)
            cost = cost.rewrite(pattern, bound);
        r.cost = cost.withoutPlaces();
        r.terms = leadingTerms(cost);
        for (auto const &term : r.terms)
            for (auto const &[symbol, exponent] : term)
                if (auto const place = symbol.place())
                    r.places.try_emplace(*place, an_.placeName(*place));
        if (fd->isDependentContext())
            templates_.emplace_back(fd->getCanonicalDecl(), results_.size());
        else if (auto const *pattern = fd->getTemplateInstantiationPattern())
            instantiated_.insert(pattern->getCanonicalDecl());
        results_.push_back(std::move(r));
        return true;
    }

    // After the whole source file was visited: mark the results for the code of templates.
    void markTemplates() {
        // an instance can miss code that has an error, so it does not stand for the template
        bool const isWhole = !hasCompileErrors(ctx_.getDiagnostics());
        for (auto const &[fd, index] : templates_) {
            auto const *def = fd->getDefinition() ? fd->getDefinition() : fd;
            results_[index].hasInstance = isWhole && instantiated_.contains(fd) && CompleteInInstances::check(def);
        }
    }

  private:
    ASTContext &ctx_;
    CostAnalyzer &an_;
    Options const &opts_;
    std::vector<Result> &results_;
    // by canonical declaration
    std::vector<std::pair<FunctionDecl const *, std::size_t>> templates_; // with the index of its result
    std::set<FunctionDecl const *> instantiated_;                         // the templates of the reported instances
};

class Consumer : public ASTConsumer {
  public:
    Consumer(Options const &opts, std::vector<Result> &results, std::size_t &analyzed)
        : opts_(opts), results_(results), analyzed_(analyzed) {}
    void HandleTranslationUnit(ASTContext &ctx) override {
        ++analyzed_;
        WithoutDirectories const callbacks;
        PrintingPolicy policy = ctx.getPrintingPolicy();
        policy.Callbacks = &callbacks;
        ctx.setPrintingPolicy(policy);
        OverriderCollector collector;
        collector.TraverseDecl(ctx.getTranslationUnitDecl());
        CostAnalyzer an(ctx, opts_.partitioned, std::move(collector.overriders));
        Visitor visitor(ctx, an, opts_, results_);
        visitor.TraverseDecl(ctx.getTranslationUnitDecl());
        visitor.markTemplates();
        policy.Callbacks = nullptr; // they end here
        ctx.setPrintingPolicy(policy);
    }

  private:
    Options const &opts_;
    std::vector<Result> &results_;
    std::size_t &analyzed_;
};

class Action : public ASTFrontendAction {
  public:
    Action(Options const &opts, std::vector<Result> &results, std::size_t &analyzed, bool &hasErrors)
        : opts_(opts), results_(results), analyzed_(analyzed), hasErrors_(hasErrors) {}

  protected:
    std::unique_ptr<ASTConsumer> CreateASTConsumer(CompilerInstance &, StringRef) override {
        return std::make_unique<Consumer>(opts_, results_, analyzed_);
    }
    void EndSourceFileAction() override { hasErrors_ |= hasCompileErrors(getCompilerInstance().getDiagnostics()); }

  private:
    Options const &opts_;
    std::vector<Result> &results_;
    std::size_t &analyzed_;
    bool &hasErrors_;
};

class Factory : public tooling::FrontendActionFactory {
  public:
    // `analyzed` counts the translation units that were parsed, with or without errors
    Factory(Options const &opts, std::vector<Result> &results, std::size_t &analyzed, bool &hasErrors)
        : opts_(opts), results_(results), analyzed_(analyzed), hasErrors_(hasErrors) {}
    std::unique_ptr<FrontendAction> create() override {
        return std::make_unique<Action>(opts_, results_, analyzed_, hasErrors_);
    }

  private:
    Options const &opts_;
    std::vector<Result> &results_;
    std::size_t &analyzed_;
    bool &hasErrors_;
};

// The commands of one file. Clang ends the program if it cannot enter the directory of a command, which is common in an
// outdated database, so the commands for which that would happen are left out.
class UsableCommands : public tooling::CompilationDatabase {
  public:
    UsableCommands(CompilationDatabase const &all, std::string const &path)
        : commands_(all.getCompileCommands(tooling::getAbsolutePath(path))) {
        auto const found = commands_.size();
        std::erase_if(commands_, [](tooling::CompileCommand const &command) {
            // the `/.` can only be found if the directory can be entered
            return !command.Directory.empty() && !llvm::sys::fs::is_directory(command.Directory + "/.");
        });
        complete_ = found > 0 && commands_.size() == found;
        for (auto &command : commands_)
            removeGuess(all, command);
    }
    [[nodiscard]] std::vector<tooling::CompileCommand> getCompileCommands(StringRef) const override {
        return commands_;
    }

    [[nodiscard]] std::size_t size() const { return commands_.size(); }
    [[nodiscard]] bool complete() const { return complete_; } // there are commands, and none was left out

  private:
    // the command of a file that is not in the database comes from a similar file
    static void removeGuess(CompilationDatabase const &all, tooling::CompileCommand &command) {
        StringRef similar = command.Heuristic;
        if (!similar.consume_front("inferred from "))
            return;
        SmallString<128> path = similar;
        llvm::sys::path::make_absolute(command.Directory, path);
        for (auto const &original : all.getCompileCommands(tooling::getAbsolutePath(path)))
            command.CommandLine = withoutGuessedLanguage(std::move(command.CommandLine), similar, original.CommandLine);
    }

    std::vector<tooling::CompileCommand> commands_;
    bool complete_ = false;
};

} // namespace

// Analyze the given source files (compiled with the flags from the compilation database, see csa.flags). The input need
// not compile: the returned results cover whatever Clang's error recovery leaves of it.
export Analysis analyze(tooling::CompilationDatabase const &compilations, std::vector<std::string> const &sourcePaths,
                        Options const &options, bool hideDiagnostics = false) {
    Analysis analysis;
    IgnoringDiagConsumer ignore;
    // one tool per file: the status of a run does not say which file failed, nor whether it was analyzed nevertheless
    for (auto const &path : sourcePaths) {
        UsableCommands const commands(compilations, path);
        tooling::ClangTool tool(commands, path);
        if (!options.trustCompileFlags)
            tool.appendArgumentsAdjuster([&](tooling::CommandLineArguments const &args, StringRef file) {
                return allowedFlags(args, file.str(), CSA_CLANG_COMPILER, analysis.droppedFlags);
            });
        // after the filter, which it does not need: it adds nothing of the database
        tool.appendArgumentsAdjuster(preferCxx);
        tool.appendArgumentsAdjuster(tooling::getInsertArgumentAdjuster(
            // no error may stop the rest, see Action::EndSourceFileAction
            {"-fsyntax-only", "-resource-dir", CSA_CLANG_RESOURCE_DIR, "-ferror-limit=0", "-Wno-fatal-errors"},
            tooling::ArgumentInsertPosition::END));
        if (hideDiagnostics)
            tool.setDiagnosticConsumer(&ignore);

        std::size_t analyzed = 0;
        bool hasErrors = false;
        Factory factory(options, analysis.results, analyzed, hasErrors);
        tool.run(&factory); // return code ignored: it is also an error if the input does not compile
        // a database can have several commands for one file
        if (!commands.complete() || analyzed < commands.size())
            analysis.notAnalyzed.push_back(path);
        if (hasErrors)
            analysis.compileErrors.push_back(path);
    }
    std::ranges::sort(analysis.results, [](Result const &a, Result const &b) {
        return std::tie(a.file, a.line) < std::tie(b.file, b.line);
    });
    // the instances say more
    std::erase_if(analysis.results, [](Result const &result) { return result.hasInstance; });
    std::ranges::sort(analysis.droppedFlags);
    auto const duplicates = std::ranges::unique(analysis.droppedFlags);
    analysis.droppedFlags.erase(duplicates.begin(), duplicates.end());
    return analysis;
}

} // namespace csa
