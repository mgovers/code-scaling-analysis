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
//  - other calls are constant
//  - branches are summed (upper bound)
// The input may contain errors: Clang's error recovery still yields an AST that is analyzed as far as possible.
module;

#include "clang/AST/ASTConsumer.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/PrettyPrinter.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendAction.h"
#include "clang/Tooling/CommonOptionsParser.h"
#include "clang/Tooling/Tooling.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/raw_ostream.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <vector>

export module csa.analysis;

import csa.polynomial;

using namespace clang;

namespace csa {

export struct Options {
    // also analyze functions defined in files whose path contains this substring (default: only the main file)
    std::string pathFilter;
};

export struct Result {
    std::string name;
    std::string file;
    unsigned line;
    Poly cost;
    bool recursive = false;
};

namespace {
// ---- analysis --------------------------------------------------------------------------------------------------

// standard algorithms / range adaptors that are linear in (the size of) their range argument
const std::set<std::string> linearCalls = {
    "transform",   "accumulate",  "reduce", "for_each",      "copy",        "copy_if",   "fill",
    "find",        "find_if",     "count",  "count_if",      "any_of",      "all_of",    "none_of",
    "equal",       "to",          "filter", "reverse",       "remove",      "remove_if", "replace",
    "min_element", "max_element", "iota",   "inner_product", "partial_sum",
};
const std::set<std::string> nlognCalls = {"sort", "stable_sort", "partial_sort", "nth_element"};

class Analyzer {
  public:
    explicit Analyzer(ASTContext &ctx) : ctx_(ctx), pp_(ctx.getPrintingPolicy()) { pp_.SuppressScope = false; }

    Poly functionCost(FunctionDecl const *fd, bool &recursive) {
        fd = fd->getCanonicalDecl();
        if (auto it = memo_.find(fd); it != memo_.end())
            return it->second;
        if (inProgress_.contains(fd)) {
            recursive = true;
            return Poly::symbol("depth(" + fd->getNameAsString() + ")");
        }
        inProgress_.insert(fd);
        Poly p = Poly::constant(1);
        if (auto const *body = definitionBody(fd))
            p += cost(body, recursive);
        inProgress_.erase(fd);
        return memo_[fd] = p;
    }

  private:
    ASTContext &ctx_;
    PrintingPolicy pp_;
    std::map<FunctionDecl const *, Poly> memo_;
    std::set<FunctionDecl const *> inProgress_;
    std::string pipeLhs_; // range on the left of the operator| currently being evaluated

    static Stmt const *definitionBody(FunctionDecl const *fd) {
        FunctionDecl const *def = nullptr;
        if (fd->hasBody(def))
            return def->getBody();
        if (auto const *pattern = fd->getTemplateInstantiationPattern(); pattern && pattern->hasBody(def))
            return def->getBody();
        return nullptr;
    }

    std::string print(Stmt const *s) {
        std::string out;
        llvm::raw_string_ostream os(out);
        if (s)
            s->printPretty(os, nullptr, pp_);
        // member access through `this` is noise in a symbol name
        for (std::size_t pos; (pos = out.find("this->")) != std::string::npos;)
            out.erase(pos, 6);
        // `v.begin()` / `v.end()` bound the same range as `v`
        for (std::string suffix : {".begin()", ".end()", ".cbegin()", ".cend()"})
            if (out.size() > suffix.size() && out.compare(out.size() - suffix.size(), suffix.size(), suffix) == 0)
                out.resize(out.size() - suffix.size());
        return out;
    }

    std::string loopSymbol(Stmt const *s, char const *what) {
        return std::string(what) + "@" +
               std::to_string(ctx_.getSourceManager().getPresumedLineNumber(s->getBeginLoc()));
    }

    // name of the called function, also when the call is unresolved because of errors
    std::string calleeName(Expr const *call) {
        if (auto const *c = dyn_cast<CallExpr>(call))
            if (auto const *fd = c->getDirectCallee())
                return fd->getNameAsString();
        Expr const *callee = nullptr;
        if (auto const *c = dyn_cast<CallExpr>(call))
            callee = c->getCallee();
        else if (auto const *r = dyn_cast<RecoveryExpr>(call); r && !r->subExpressions().empty())
            callee = r->subExpressions().front();
        if (!callee)
            return {};
        callee = callee->IgnoreParenImpCasts();
        if (auto const *u = dyn_cast<UnresolvedLookupExpr>(callee))
            return u->getName().getAsString();
        if (auto const *d = dyn_cast<DeclRefExpr>(callee))
            return d->getNameInfo().getAsString();
        if (auto const *d = dyn_cast<DependentScopeDeclRefExpr>(callee))
            return d->getDeclName().getAsString();
        if (auto const *m = dyn_cast<MemberExpr>(callee))
            return m->getMemberNameInfo().getAsString();
        return {};
    }

    Poly callCost(Expr const *call, bool &rec) {
        std::string name = calleeName(call);
        auto args = [&](Expr const *c) {
            std::vector<Expr const *> v;
            if (auto const *ce = dyn_cast<CallExpr>(c))
                for (auto const *a : ce->arguments())
                    v.push_back(a);
            return v;
        };
        Poly argCost;
        for (auto const *a : args(call))
            argCost += cost(a, rec);

        // piping: `range | adaptor(...)`: the adaptor works on the range on the left
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(call); op && op->getOperator() == OO_Pipe) {
            // evaluate rhs with knowledge of the lhs
            auto saved = pipeLhs_;
            Poly c = Poly::constant(1);
            c += cost(op->getArg(0), rec);
            pipeLhs_ = print(op->getArg(0));
            c += cost(op->getArg(1), rec);
            pipeLhs_ = saved;
            return c;
        }

        bool nlogn = nlognCalls.contains(name);
        if (linearCalls.contains(name) || nlogn) {
            std::string range = pipeLhs_;
            for (auto const *a : args(call)) {
                if (!range.empty())
                    break;
                if (!isa<LambdaExpr>(a->IgnoreParenImpCasts()))
                    range = print(a->IgnoreImplicit());
            }
            if (range.empty())
                range = "range";
            Poly n = Poly::symbol("count(" + range + ")");
            Poly perElement = Poly::constant(1);
            for (auto const *a : args(call))
                if (auto const *l = dyn_cast<LambdaExpr>(a->IgnoreParenImpCasts()))
                    perElement += cost(l->getBody(), rec);
            Poly c = n * perElement;
            if (nlogn)
                c = c * Poly::symbol("log(count(" + range + "))");
            pipeLhs_.clear();
            return c + argCost;
        }

        Poly c = Poly::constant(1) + argCost;
        FunctionDecl const *fd = nullptr;
        if (auto const *ce = dyn_cast<CallExpr>(call))
            fd = ce->getDirectCallee();
        if (fd && !ctx_.getSourceManager().isInSystemHeader(fd->getLocation()))
            c += functionCost(fd, rec);
        return c;
    }

    Poly cost(Stmt const *s, bool &rec) {
        if (!s)
            return {};

        switch (s->getStmtClass()) {
        case Stmt::ForStmtClass: {
            auto const *f = cast<ForStmt>(s);
            Poly body = Poly::constant(1) + cost(f->getCond(), rec) + cost(f->getInc(), rec) + cost(f->getBody(), rec);
            std::string sym = loopSymbol(s, "iter");
            if (auto const *cond = dyn_cast_or_null<BinaryOperator>(f->getCond())) {
                Expr const *bound = cond->getRHS()->IgnoreParenImpCasts();
                if (!bound->isValueDependent())
                    if (auto v = bound->getIntegerConstantExpr(ctx_))
                        return cost(f->getInit(), rec) + Poly::constant(std::max<long>(v->getSExtValue(), 1)) * body;
                sym = print(bound);
            }
            return cost(f->getInit(), rec) + Poly::symbol(sym) * body;
        }
        case Stmt::CXXForRangeStmtClass: {
            auto const *f = cast<CXXForRangeStmt>(s);
            Poly body = Poly::constant(1) + cost(f->getBody(), rec);
            return cost(f->getRangeInit(), rec) + Poly::symbol("count(" + print(f->getRangeInit()) + ")") * body;
        }
        case Stmt::WhileStmtClass: {
            auto const *w = cast<WhileStmt>(s);
            return Poly::symbol(loopSymbol(s, "iter")) *
                   (Poly::constant(1) + cost(w->getCond(), rec) + cost(w->getBody(), rec));
        }
        case Stmt::DoStmtClass: {
            auto const *w = cast<DoStmt>(s);
            return Poly::symbol(loopSymbol(s, "iter")) *
                   (Poly::constant(1) + cost(w->getCond(), rec) + cost(w->getBody(), rec));
        }
        case Stmt::LambdaExprClass: // body is accounted for where it is called
            return {};
        case Stmt::CallExprClass:
        case Stmt::CXXMemberCallExprClass:
        case Stmt::CXXOperatorCallExprClass:
        case Stmt::RecoveryExprClass:
            if (auto const *e = dyn_cast<Expr>(s); e && (isa<CallExpr>(e) || !calleeName(e).empty()))
                return callCost(e, rec);
            break;
        case Stmt::BinaryOperatorClass:
        case Stmt::CompoundAssignOperatorClass:
        case Stmt::UnaryOperatorClass:
        case Stmt::ArraySubscriptExprClass:
        case Stmt::ConditionalOperatorClass:
        case Stmt::ReturnStmtClass:
            return Poly::constant(1) + children(s, rec);
        default:
            break;
        }
        return children(s, rec);
    }

    Poly children(Stmt const *s, bool &rec) {
        Poly p;
        for (auto const *c : s->children())
            p += cost(c, rec);
        return p;
    }
};

class Visitor : public RecursiveASTVisitor<Visitor> {
  public:
    Visitor(ASTContext &ctx, Analyzer &an, Options const &opts, std::vector<Result> &results)
        : ctx_(ctx), an_(an), opts_(opts), results_(results) {}
    bool shouldVisitTemplateInstantiations() const { return true; }

    bool VisitFunctionDecl(FunctionDecl *fd) {
        auto &sm = ctx_.getSourceManager();
        if (!fd->isThisDeclarationADefinition() || fd->isImplicit())
            return true;
        bool wanted = sm.isInMainFile(fd->getLocation()) ||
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
            r.name += "<";
            llvm::raw_string_ostream os(r.name);
            for (unsigned i = 0; i < args->size(); ++i) {
                if (i)
                    os << ", ";
                args->get(i).print(ctx_.getPrintingPolicy(), os, true);
            }
            os << ">";
        }
        r.file = sm.getFilename(fd->getLocation()).str();
        r.line = sm.getPresumedLineNumber(fd->getLocation());
        r.cost = an_.functionCost(fd, r.recursive);
        results_.push_back(std::move(r));
        return true;
    }

  private:
    ASTContext &ctx_;
    Analyzer &an_;
    Options const &opts_;
    std::vector<Result> &results_;
};

class Consumer : public ASTConsumer {
  public:
    Consumer(Options const &opts, std::vector<Result> &results) : opts_(opts), results_(results) {}
    void HandleTranslationUnit(ASTContext &ctx) override {
        Analyzer an(ctx);
        Visitor(ctx, an, opts_, results_).TraverseDecl(ctx.getTranslationUnitDecl());
    }

  private:
    Options const &opts_;
    std::vector<Result> &results_;
};

class Action : public ASTFrontendAction {
  public:
    Action(Options const &opts, std::vector<Result> &results) : opts_(opts), results_(results) {}
    std::unique_ptr<ASTConsumer> CreateASTConsumer(CompilerInstance &, StringRef) override {
        return std::make_unique<Consumer>(opts_, results_);
    }

  private:
    Options const &opts_;
    std::vector<Result> &results_;
};

class Factory : public tooling::FrontendActionFactory {
  public:
    Factory(Options const &opts, std::vector<Result> &results) : opts_(opts), results_(results) {}
    std::unique_ptr<FrontendAction> create() override { return std::make_unique<Action>(opts_, results_); }

  private:
    Options const &opts_;
    std::vector<Result> &results_;
};

} // namespace

// Analyze the given source files (compiled with the flags from the compilation database). The input need not compile:
// the returned results cover whatever Clang's error recovery leaves of it.
export std::vector<Result> analyze(tooling::CompilationDatabase const &compilations,
                                   std::vector<std::string> const &sourcePaths, Options const &options,
                                   bool hideDiagnostics = false) {
    tooling::ClangTool tool(compilations, sourcePaths);
    tool.appendArgumentsAdjuster(tooling::getInsertArgumentAdjuster(
        {"-fsyntax-only", "-resource-dir", CSA_CLANG_RESOURCE_DIR, "-ferror-limit=0"},
        tooling::ArgumentInsertPosition::END));
    IgnoringDiagConsumer ignore;
    if (hideDiagnostics)
        tool.setDiagnosticConsumer(&ignore);

    std::vector<Result> results;
    Factory factory(options, results);
    tool.run(&factory); // return code ignored: input may not compile yet
    std::ranges::sort(
        results, [](Result const &a, Result const &b) { return std::tie(a.file, a.line) < std::tie(b.file, b.line); });
    return results;
}

} // namespace csa
