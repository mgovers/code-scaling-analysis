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

#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

export module csa.cost;

import csa.polynomial;
import csa.symbols;
import csa.loops;
import csa.calls;

using namespace clang;

namespace csa {

export struct FunctionCost {
    Poly cost;
    bool recursive = false;
};

export class CostAnalyzer final : private CostModel {
  public:
    // `partitioned`: see Options::partitioned; it has to outlive the analyzer
    CostAnalyzer(ASTContext const &ctx, std::vector<std::string> const &partitioned, Overriders overriders)
        : symbols_(ctx), loops_(ctx, symbols_, partitioned),
          calls_(ctx, symbols_, loops_, std::move(overriders), *this) {}
    // the parts refer to each other
    CostAnalyzer(CostAnalyzer const &) = delete;
    CostAnalyzer &operator=(CostAnalyzer const &) = delete;

    FunctionCost analyze(FunctionDecl const *fd) {
        recursive_ = false;
        Poly p = functionCost(fd);
        return {std::move(p), recursive_};
    }

  private:
    Symbols symbols_;
    LoopNest loops_;
    CallAnalyzer calls_;
    std::map<FunctionDecl const *, Poly> memo_;
    std::vector<FunctionDecl const *> inProgress_; // the innermost one last
    bool recursive_ = false; // whether the function passed to analyze() turned out to reach a recursive call

    Poly functionCost(FunctionDecl const *fd) override {
        fd = fd->getCanonicalDecl();
        if (auto it = memo_.find(fd); it != memo_.end())
            return it->second;
        auto const *def = definition(fd);
        if (std::ranges::contains(inProgress_, def ? def : fd)) {
            recursive_ = true;
            return Poly::symbol(Symbol{SizeKind::depth, {fd->getNameAsString()}});
        }
        inProgress_.push_back(def ? def : fd);
        Poly p = Poly::constant(1);
        if (def) {
            auto const scope = loops_.enterFunction();
            p += cost(def->getBody());
        }
        inProgress_.pop_back();
        return memo_[fd] = p;
    }

    FunctionDecl const *currentFunction() const override { return inProgress_.back(); }

    Poly cost(Stmt const *s) override {
        if (!s)
            return {};
        if (auto call = calls_.tryCost(s))
            return *std::move(call);

        switch (s->getStmtClass()) {
        case Stmt::ForStmtClass: {
            auto const *f = cast<ForStmt>(s);
            Poly loop = loopCost(f, f->getCond(), f->getInc(), f->getBody());
            return cost(f->getInit()) + loop;
        }
        case Stmt::CXXForRangeStmtClass: {
            auto const *f = cast<CXXForRangeStmt>(s);
            Poly loop = loopCost(f, f->getBody());
            return cost(f->getRangeInit()) + loop;
        }
        case Stmt::WhileStmtClass: {
            auto const *w = cast<WhileStmt>(s);
            return loopCost(w, w->getCond(), w->getBody());
        }
        case Stmt::DoStmtClass: {
            auto const *w = cast<DoStmt>(s);
            return loopCost(w, w->getCond(), w->getBody());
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

    // the cost of all iterations of `loop`, which each evaluate `parts`
    Poly loopCost(auto const *loop, auto const *...parts) {
        Loop const described = loops_.describe(loop);
        Poly body = Poly::constant(1);
        {
            auto const scope = loops_.enter(described);
            ((body += cost(parts)), ...);
        }
        return repeat(described.iterations, described.id, described.partitionOf, body);
    }

    Poly children(Stmt const *s) {
        Poly p;
        for (auto const *c : s->children())
            p += cost(c);
        return p;
    }
};

} // namespace csa
