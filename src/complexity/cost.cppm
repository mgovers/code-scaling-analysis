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

#include <map>
#include <set>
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
    SymbolPrinter symbols_;
    LoopNest loops_;
    CallAnalyzer calls_;
    std::map<FunctionDecl const *, Poly> memo_;
    std::set<FunctionDecl const *> inProgress_;
    bool recursive_ = false; // whether the function passed to analyze() turned out to reach a recursive call

    Poly functionCost(FunctionDecl const *fd) override {
        fd = fd->getCanonicalDecl();
        if (auto it = memo_.find(fd); it != memo_.end())
            return it->second;
        if (inProgress_.contains(fd)) {
            recursive_ = true;
            return Poly::symbol("depth(" + fd->getNameAsString() + ")");
        }
        inProgress_.insert(fd);
        Poly p = Poly::constant(1);
        if (auto const *body = definitionBody(fd))
            p += cost(body);
        inProgress_.erase(fd);
        return memo_[fd] = p;
    }

    Poly cost(Stmt const *s) override {
        if (!s)
            return {};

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
        case Stmt::CallExprClass:
        case Stmt::CXXMemberCallExprClass:
        case Stmt::CXXOperatorCallExprClass:
        case Stmt::RecoveryExprClass:
            if (auto const *e = dyn_cast<Expr>(s); e && isCall(e))
                return calls_.cost(e);
            break;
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
        loops_.enter(described);
        Poly body = Poly::constant(1);
        ((body += cost(parts)), ...);
        loops_.leave();
        return described.repeat(body);
    }

    Poly children(Stmt const *s) {
        Poly p;
        for (auto const *c : s->children())
            p += cost(c);
        return p;
    }
};

} // namespace csa
