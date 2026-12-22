// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// The recursion over statements and functions that adds up their costs. See analysis.cppm for the cost model.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"
#include "clang/UnifiedSymbolResolution/USRGeneration.h"
#include "llvm/ADT/SmallString.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

export module csa.cost;

import csa.polynomial;
import csa.symbols;
import csa.loops;
import csa.summary;
import csa.calls;

using namespace clang;

namespace csa {

export class CostAnalyzer final : private CostEvaluator {
  public:
    // `partitioned`: see Options::partitioned; it has to outlive the analyzer
    CostAnalyzer(ASTContext const &ctx, std::vector<std::string> const &partitioned, Overriders overriders)
        : symbols_(ctx), loops_(ctx, symbols_, partitioned),
          calls_(ctx, symbols_, loops_, std::move(overriders), *this) {}
    // the parts refer to each other
    CostAnalyzer(CostAnalyzer const &) = delete;
    CostAnalyzer &operator=(CostAnalyzer const &) = delete;

    // the summary lives as long as the analyzer
    FunctionSummary const &analyze(FunctionDecl const *fd) { return summary(fd); }

  private:
    Symbols symbols_;
    LoopNest loops_;
    CallAnalyzer calls_;
    std::map<FunctionDecl const *, FunctionSummary> summaries_; // by canonical declaration

    // the functions whose bodies are being visited, each called by the one before it
    struct Visit {
        FunctionDecl const *function;
        bool recursive = false; // whether a call to a recursive function was found so far
    };
    std::vector<Visit> visits_;

    FunctionDecl const *currentFunction() const override { return visits_.back().function; }

    FunctionSummary const &summary(FunctionDecl const *fd) override {
        auto const [it, isNew] = summaries_.try_emplace(fd->getCanonicalDecl());
        FunctionSummary &result = it->second; // stays where it is when others are added
        if (isNew) {
            auto const *def = definition(fd);
            result.id = idOf(fd);
            if (def)
                for (auto const *param : def->parameters())
                    result.params.push_back(symbols_.name(param).variable);
            // what a call to `fd` finds as long as its body is being visited: a recursion
            result.cost = Poly::symbol(Symbol{SizeKind::depth, {fd->getNameAsString()}});
            result.recursive = true;

            visits_.push_back({def ? def : fd});
            Poly cost = Poly::constant(1);
            if (def) {
                auto const scope = loops_.enterFunction(def);
                cost += this->cost(def->getBody());
            }
            result.cost = std::move(cost);
            result.recursive = visits_.back().recursive;
            visits_.pop_back();
        }
        if (result.recursive && !visits_.empty())
            visits_.back().recursive = true;
        return result;
    }

    static std::string idOf(FunctionDecl const *fd) {
        llvm::SmallString<128> usr;
        bool const failed = index::generateUSRForDecl(fd, usr);
        return failed ? fd->getQualifiedNameAsString() : std::string(usr);
    }

    Poly cost(Stmt const *s) override {
        if (!s)
            return {};
        if (auto call = calls_.tryCost(s))
            return *std::move(call);

        switch (s->getStmtClass()) {
        case Stmt::ForStmtClass: {
            auto const *f = cast<ForStmt>(s);
            Poly loop = repeated(loops_.describe(f), {f->getCond(), f->getInc(), f->getBody()});
            return cost(f->getInit()) + loop;
        }
        case Stmt::CXXForRangeStmtClass: {
            auto const *f = cast<CXXForRangeStmt>(s);
            Poly loop = repeated(loops_.describe(f), {f->getBody()});
            return cost(f->getRangeInit()) + loop;
        }
        case Stmt::WhileStmtClass: {
            auto const *w = cast<WhileStmt>(s);
            return repeated(loops_.describe(w), {w->getCond(), w->getBody()});
        }
        case Stmt::DoStmtClass: {
            auto const *w = cast<DoStmt>(s);
            return repeated(loops_.describe(w), {w->getCond(), w->getBody()});
        }
        case Stmt::LambdaExprClass: // body is accounted for where it is called
            return {};
        case Stmt::BinaryOperatorClass:
        case Stmt::CompoundAssignOperatorClass:
        case Stmt::UnaryOperatorClass:
        case Stmt::ArraySubscriptExprClass:
        case Stmt::ConditionalOperatorClass:
        case Stmt::ReturnStmtClass:
            return Poly::constant(1) + children(s);
        default:
            break;
        }
        return children(s);
    }

    Poly repeated(Loop const &loop, std::vector<Stmt const *> const &parts) override {
        Poly body = Poly::constant(1);
        {
            auto const scope = loops_.enter(loop);
            for (auto const *part : parts)
                body += cost(part);
        }
        return repeat(loop.iterations, loop.id, loop.partitionOf, body);
    }

    Poly children(Stmt const *s) {
        Poly p;
        for (auto const *c : s->children())
            p += cost(c);
        return p;
    }
};

} // namespace csa
