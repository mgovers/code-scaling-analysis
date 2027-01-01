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
#include "clang/Basic/SourceManager.h"

#include <functional>
#include <map>
#include <set>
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
        : ctx_(ctx), symbols_(ctx), loops_(ctx, symbols_, partitioned),
          calls_(ctx, symbols_, loops_, std::move(overriders), *this) {}
    // the parts refer to each other
    CostAnalyzer(CostAnalyzer const &) = delete;
    CostAnalyzer &operator=(CostAnalyzer const &) = delete;

    // What is reported for a function: its summary, and the cost of the copies of containers that it makes itself.
    // Callers list those, because the size of what is copied depends on more than on what they pass. The result lives
    // as long as the analyzer.
    FunctionSummary const &analyze(FunctionDecl const *fd) {
        FunctionSummary const &called = summary(fd);
        if (!called.hasCopies || called.recursive) // a recursion is only known while the functions in it are visited
            return called;
        auto const [it, isNew] = reports_.try_emplace(fd->getCanonicalDecl(), called);
        if (isNew)
            visit(it->second, fd, true);
        return it->second;
    }
    std::string const &placeName(PlaceId id) const { return symbols_.placeName(id); }

  private:
    ASTContext const &ctx_;
    Symbols symbols_;
    LoopNest loops_;
    CallAnalyzer calls_;
    std::map<FunctionDecl const *, FunctionSummary> summaries_; // for callers, by canonical declaration
    std::map<FunctionDecl const *, FunctionSummary> reports_;   // of functions that copy containers

    // the functions whose bodies are being visited, each called by the one before it
    struct Visit {
        FunctionDecl const *function;
        bool recursive = false; // whether a call to a recursive function was found so far
        std::set<std::string> notCounted = {};
        bool isReport = false;    // whether copies are counted, see analyze
        bool hasCopies = false;   // see FunctionSummary
        bool isInDefault = false; // in a default value: a name in it can be that of another variable here
        // how often its code is repeated by jumping back; these loops can be anywhere, so they count for all of it
        Poly jumps = Poly::constant(1);
    };
    std::vector<Visit> visits_;

    FunctionDecl const *currentFunction() const override { return visits_.back().function; }
    void leaveOut(std::string what) override { visits_.back().notCounted.insert(std::move(what)); }
    bool countsCopy() override {
        Visit &visit = visits_.back();
        visit.hasCopies = visit.hasCopies || !visit.isInDefault;
        return visit.isReport && !visit.isInDefault;
    }

    Poly defaultCost(Expr const *value) override {
        bool const wasInDefault = std::exchange(visits_.back().isInDefault, true);
        Poly result = cost(value).withoutConstant();
        visits_.back().isInDefault = wasInDefault;
        return result;
    }

    FunctionSummary const &summary(FunctionDecl const *fd) override {
        auto const [it, isNew] = summaries_.try_emplace(fd->getCanonicalDecl());
        FunctionSummary &result = it->second; // stays where it is when others are added
        if (isNew) {
            auto const *def = definition(fd);
            if (def)
                for (auto const *param : def->parameters())
                    result.params.push_back(symbols_.name(param).variable);
            // What a call to `fd` finds as long as its body is being visited: a recursion. Its place tells functions
            // with the same name in two classes apart.
            Name name{.text = fd->getNameAsString(), .place = symbols_.place((def ? def : fd)->getLocation())};
            result.cost = Poly::symbol(Symbol{SizeKind::depth, std::move(name)});
            result.recursive = true;
            visit(result, fd, false);
        }
        if (!visits_.empty()) {
            visits_.back().recursive = visits_.back().recursive || result.recursive;
            visits_.back().notCounted.insert_range(result.notCounted);
        }
        return result;
    }

    void visit(FunctionSummary &result, FunctionDecl const *fd, bool isReport) {
        auto const *def = definition(fd);
        visits_.push_back({.function = def ? def : fd, .isReport = isReport});
        Poly cost = Poly::constant(1);
        if (def) {
            auto const scope = loops_.enterFunction(def);
            cost += this->cost(def->getBody()) + calls_.memberCost(def);
            if (def->isDependentContext())
                leaveOut(templateDependent);
        }
        result.cost = cost * visits_.back().jumps;
        result.recursive = visits_.back().recursive;
        result.notCounted = std::move(visits_.back().notCounted);
        result.hasCopies = visits_.back().hasCopies;
        visits_.pop_back();
    }

    bool isConstant(std::function<Poly()> const &evaluate) override {
        visits_.push_back({currentFunction()}); // what is left out does not belong to the current function
        Poly const result = evaluate().withoutConstant();
        Visit const visit = std::move(visits_.back());
        visits_.pop_back();
        return !visit.recursive && visit.notCounted.empty() && result.terms.empty();
    }

    Poly cost(Stmt const *s) override {
        if (!s)
            return {};
        if (auto call = calls_.tryCost(s))
            return *std::move(call);

        switch (s->getStmtClass()) {
        case Stmt::ForStmtClass: {
            auto const *f = cast<ForStmt>(s);
            Poly const loop = repeated(loops_.describe(f), {f->getCond(), f->getInc(), f->getBody()},
                                       {f->getConditionVariableDeclStmt()});
            return cost(f->getInit()) + loop;
        }
        case Stmt::CXXForRangeStmtClass: {
            auto const *f = cast<CXXForRangeStmt>(s);
            Poly const functions = calls_.walkCost(f->getRangeInit());
            // what the iterators do is not in the code, but it can be more than a constant
            Poly const loop =
                repeated(loops_.describe(f), {f->getBody()}, {f->getCond(), f->getInc(), f->getLoopVarStmt()});
            Poly const hidden = cost(f->getInit()) + cost(f->getBeginStmt()) + cost(f->getEndStmt());
            return cost(f->getRangeInit()) + functions + loop + hidden.withoutConstant();
        }
        case Stmt::WhileStmtClass: {
            auto const *w = cast<WhileStmt>(s);
            return repeated(loops_.describe(w), {w->getCond(), w->getBody()}, {w->getConditionVariableDeclStmt()});
        }
        case Stmt::DoStmtClass: {
            auto const *w = cast<DoStmt>(s);
            // `do {...} while (false)`, as in many macros, is not a loop; but `f(v) && false` calls `f`
            bool again = true;
            if (!w->getCond()->isValueDependent() && w->getCond()->EvaluateAsBooleanCondition(again, ctx_) && !again)
                return cost(w->getBody()) + cost(w->getCond());
            return repeated(loops_.describe(w), {w->getCond(), w->getBody()});
        }
        case Stmt::LambdaExprClass: { // body is accounted for where it is called
            Poly captures;
            for (auto const *init : cast<LambdaExpr>(s)->capture_inits())
                captures += cost(init);
            return captures.withoutConstant();
        }
        case Stmt::InitListExprClass: // `Item items[8]{}`: the elements that are not written
            return children(s) + cost(cast<InitListExpr>(s)->getArrayFiller()).withoutConstant();
        case Stmt::CXXParenListInitExprClass:
            return children(s) + cost(cast<CXXParenListInitExpr>(s)->getArrayFiller()).withoutConstant();
        case Stmt::CXXDefaultArgExprClass:
            return defaultCost(cast<CXXDefaultArgExpr>(s)->getExpr());
        case Stmt::CXXDefaultInitExprClass:
            return defaultCost(cast<CXXDefaultInitExpr>(s)->getExpr());
        case Stmt::UnaryExprOrTypeTraitExprClass: // not evaluated
        case Stmt::CXXNoexceptExprClass:
        case Stmt::RequiresExprClass:
        case Stmt::ConceptSpecializationExprClass:
            return Poly::constant(1);
        case Stmt::GotoStmtClass:
        case Stmt::IndirectGotoStmtClass: {
            auto const *jump = dyn_cast<GotoStmt>(s);
            auto const &sources = ctx_.getSourceManager();
            if (!jump || !jump->getLabel()->getStmt() ||
                !sources.isBeforeInTranslationUnit(s->getBeginLoc(), jump->getLabel()->getStmt()->getBeginLoc()))
                visits_.back().jumps = visits_.back().jumps * (Poly::constant(1) + loops_.placeholder(s));
            break;
        }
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
        return repeated(loop, parts, {});
    }

    // `hidden`: what each iteration does too, but of which a constant is not worth mentioning
    Poly repeated(Loop const &loop, std::vector<Stmt const *> const &parts, std::vector<Stmt const *> const &hidden) {
        Poly body = Poly::constant(1);
        {
            auto const scope = loops_.enter(loop);
            for (auto const *part : parts)
                body += cost(part);
            for (auto const *part : hidden)
                body += cost(part).withoutConstant();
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
