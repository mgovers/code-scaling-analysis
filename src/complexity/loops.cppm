// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// How often loops run: loop sizes, partitions of sparse structures and iteration caps.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"
#include "clang/Basic/SourceManager.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

export module csa.loops;

import csa.polynomial;
import csa.symbols;

using namespace clang;

namespace csa {

namespace {

bool isTotal(Monomial const &m) {
    return std::ranges::any_of(m, [](auto const &sym) { return sym.first.starts_with("total("); });
}

bool references(Stmt const *e, ValueDecl const *variable, ValueDecl const **via) {
    if (!e || !variable)
        return false;
    if (auto const *ref = dyn_cast<DeclRefExpr>(e)) {
        if (ref->getDecl() == variable)
            return true;
        if (auto const *binding = dyn_cast<BindingDecl>(ref->getDecl());
            binding && binding->getDecomposedDecl() == variable) {
            if (via)
                *via = binding;
            return true;
        }
    }
    return std::ranges::any_of(e->children(), [&](Stmt const *child) { return references(child, variable, via); });
}

// The cap of a while/do loop that counts its iterations: a comparison between a counter that is incremented in the
// loop (`num_iter++ == max_iter`, `i < n` with `++i`) and an expression that is not (`max_iter`, `n`).
Expr const *iterationCap(Stmt const *cond, Stmt const *body) {
    std::set<ValueDecl const *> counters;
    auto collect = [&](this auto &&self, Stmt const *st) -> void {
        if (!st)
            return;
        if (auto const *u = dyn_cast<UnaryOperator>(st); u && u->isIncrementOp())
            if (auto const *ref = dyn_cast<DeclRefExpr>(u->getSubExpr()->IgnoreParenImpCasts()))
                counters.insert(ref->getDecl());
        if (auto const *c = dyn_cast<CompoundAssignOperator>(st); c && c->getOpcode() == BO_AddAssign)
            if (auto const *ref = dyn_cast<DeclRefExpr>(c->getLHS()->IgnoreParenImpCasts()))
                counters.insert(ref->getDecl());
        for (auto const *child : st->children())
            self(child);
    };
    collect(cond);
    collect(body);
    auto mentionsCounter = [&](Stmt const *st) {
        return std::ranges::any_of(counters, [&](ValueDecl const *v) { return references(st, v, nullptr); });
    };
    // A literal 0 (`num_iter == 0`: "run at least once") and a floating-point bound (a tolerance) are not counts.
    auto isCount = [&](Expr const *e) {
        e = e->IgnoreParenImpCasts();
        if (auto const *literal = dyn_cast<IntegerLiteral>(e); literal && literal->getValue() == 0)
            return false;
        return !e->getType()->isFloatingType();
    };
    auto exits = [](this auto &&self, Stmt const *st) -> bool {
        if (!st)
            return false;
        if (isa<BreakStmt, ReturnStmt, CXXThrowExpr>(st))
            return true;
        return std::ranges::any_of(st->children(), [&](Stmt const *child) { return self(child); });
    };
    // a comparison guarding a break/return/throw is the cap; otherwise the first one in the condition or body
    Expr const *guard = nullptr;
    Expr const *first = nullptr;
    auto search = [&](this auto &&self, Stmt const *st, bool guarding) -> void {
        if (!st)
            return;
        if (auto const *b = dyn_cast<BinaryOperator>(st); b && b->isComparisonOp()) {
            bool lhs = mentionsCounter(b->getLHS());
            bool rhs = mentionsCounter(b->getRHS());
            Expr const *other = lhs ? b->getRHS() : b->getLHS();
            if (lhs != rhs && isCount(other)) {
                if (guarding && !guard)
                    guard = other;
                if (!first)
                    first = other;
            }
        }
        if (auto const *branch = dyn_cast<IfStmt>(st)) {
            self(branch->getCond(), exits(branch->getThen()));
            self(branch->getThen(), false);
            self(branch->getElse(), false);
            return;
        }
        for (auto const *child : st->children())
            self(child, guarding);
    };
    if (!counters.empty()) {
        search(cond, false);
        search(body, false);
    }
    return guard ? guard : first;
}

bool isCompileTimeConstant(Expr const *e) {
    auto const *ref = dyn_cast<DeclRefExpr>(e->IgnoreParenImpCasts());
    if (!ref)
        return false;
    if (isa<NonTypeTemplateParmDecl>(ref->getDecl()))
        return true;
    auto const *var = dyn_cast<VarDecl>(ref->getDecl());
    return var && var->isConstexpr();
}

} // namespace

// One loop: how often it runs, and what the loops and calls inside it need to know about it.
export struct Loop {
    Poly iterations;
    ValueDecl const *variable = nullptr;    // the loop variable, if it declares one
    std::string rangeText = {};             // empty unless it is a range-for
    ValueDecl const *partitionOf = nullptr; // set if this loop walks a partition of that enclosing loop

    // iterations * body, except that totals over partitions inside the body already cover all iterations of this loop
    Poly repeat(Poly const &body) const {
        Poly scaled, kept;
        for (auto const &[m, c] : body.terms) {
            Poly term;
            term.terms[m] = c;
            (isTotal(m) ? kept : scaled) += term;
        }
        return iterations * scaled + kept;
    }
};

// The loops around the statement being analyzed. A loop whose bound depends on an enclosing loop variable walks a
// partition of some sequence (e.g. the rows of a sparse matrix): over all iterations of the enclosing loop it visits
// each element once, which is linear in the total, not a product.
export class LoopNest {
  public:
    // `partitioned`: see Options::partitioned
    LoopNest(ASTContext const &ctx, SymbolPrinter const &symbols, std::vector<std::string> const &partitioned)
        : ctx_(ctx), symbols_(symbols), partitioned_(partitioned) {}

    // Describe a loop inside the current nest. It only becomes part of the nest between enter() and leave().
    Loop describe(ForStmt const *f) const {
        Loop loop{Poly::symbol(placeholder(f))};
        if (auto const *decls = dyn_cast_or_null<DeclStmt>(f->getInit()); decls && decls->isSingleDecl())
            loop.variable = dyn_cast<VarDecl>(decls->getSingleDecl());
        if (auto const *cond = dyn_cast_or_null<BinaryOperator>(f->getCond())) {
            long constantBound = 0;
            Expr const *bound = cond->getRHS()->IgnoreParenImpCasts();
            if (!bound->isValueDependent())
                if (auto v = bound->getIntegerConstantExpr(ctx_))
                    constantBound = std::max<long>(v->getSExtValue(), 1);
            // a compile-time constant that cannot be evaluated yet (template parameter, constexpr member of a
            // template) does not scale with the input
            if (!constantBound && isCompileTimeConstant(bound))
                constantBound = 1;
            if (constantBound) {
                loop.iterations = Poly::constant(constantBound);
            } else {
                LoopSize size = loopSize(bound, symbols_.print(bound), false);
                loop.iterations = Poly::symbol(size.symbol);
                loop.partitionOf = size.partitionOf;
            }
        }
        return loop;
    }

    Loop describe(CXXForRangeStmt const *f) const {
        std::string range = symbols_.print(f->getRangeInit());
        LoopSize size = loopSize(f->getRangeInit(), range, true);
        return {Poly::symbol(size.symbol), f->getLoopVariable(), std::move(range), size.partitionOf};
    }

    Loop describe(WhileStmt const *w) const { return {whileIterations(w, w->getCond(), w->getBody())}; }
    Loop describe(DoStmt const *w) const { return {whileIterations(w, w->getCond(), w->getBody())}; }

    void enter(Loop loop) { enclosing_.push_back(std::move(loop)); }
    void leave() { enclosing_.pop_back(); }

    // The symbol for the size of `arg`, passed to a function that may loop over it, if it is an element of a partition
    // (a structured binding or the variable of a range-for): summed over the enclosing loop that is the total, not a
    // product.
    std::optional<std::string> partitionTotal(Expr const *arg) const {
        ValueDecl const *via = nullptr;
        int const outer = dependsOnEnclosing(arg, &via);
        if (outer < 0 || (!via && enclosing_[outer].rangeText.empty()))
            return std::nullopt;
        std::string base = via                     ? via->getNameAsString()
                           : isa<DeclRefExpr>(arg) ? enclosing_[outer].rangeText
                                                   : symbols_.print(arg);
        if (base.starts_with("count(") && base.ends_with(")"))
            base = base.substr(6, base.size() - 7);
        return "total(" + base + ")";
    }

  private:
    ASTContext const &ctx_;
    SymbolPrinter const &symbols_;
    std::vector<std::string> const &partitioned_;
    std::vector<Loop> enclosing_;

    struct LoopSize {
        std::string symbol;
        ValueDecl const *partitionOf = nullptr;
    };

    // the innermost enclosing loop whose variable occurs in `e`, if any. A structured binding (`auto [a, b] : range`)
    // refers to its loop variable too; `via` then receives that binding.
    int dependsOnEnclosing(Stmt const *e, ValueDecl const **via = nullptr) const {
        for (int i = static_cast<int>(enclosing_.size()) - 1; i >= 0; --i)
            if (references(e, enclosing_[i].variable, via))
                return i;
        return -1;
    }

    // The size symbol of a loop over `what` (a bound or range):
    //  - total(X): the loop walks a partition of an enclosing loop; summed over that loop, every element is visited
    //  once
    //  - max(X):   the loop walks the same partition as an enclosing partitioned loop (e.g. a row of a sparse matrix
    //              within a row): per outer iteration it visits one whole part, so over all parts: total(X) * max(X)
    //  - count(X) / X: a size of its own
    LoopSize loopSize(Stmt const *what, std::string const &plain, bool isRange) const {
        std::string const own = isRange ? "count(" + plain + ")" : plain;
        ValueDecl const *via = nullptr;
        int outer = dependsOnEnclosing(what, &via);
        if (outer >= 0) {
            auto const &loop = enclosing_[outer];
            // named after the structured binding if there is one (`load_gens` in `auto [bus, load_gens]`)
            // A loop directly over the enclosing loop variable (`for (x : group)`) is named after the enclosing range;
            // a loop over something derived from it (`indptr[g + 1]`, `regulators.get_element_range(i)`) walks a
            // partition of that container, which names it.
            auto const *whatExpr = dyn_cast<Expr>(what);
            auto const *direct = whatExpr ? dyn_cast<DeclRefExpr>(whatExpr->IgnoreParenImpCasts()) : nullptr;
            std::string const base = via                                 ? via->getNameAsString()
                                     : direct && !loop.rangeText.empty() ? loop.rangeText
                                                                         : plain;
            for (std::size_t i = outer + 1; i < enclosing_.size(); ++i)
                if (enclosing_[i].partitionOf == loop.variable)
                    return {"max(" + base + ")", nullptr};
            return {"total(" + base + ")", loop.variable};
        }
        for (auto const &hint : partitioned_)
            if (plain.contains(hint))
                return {"total(" + plain + ")", nullptr};
        return {own, nullptr};
    }

    // the iteration count symbol of a while/do loop: its cap if it has one, else a placeholder named after the line
    Poly whileIterations(Stmt const *loop, Stmt const *cond, Stmt const *body) const {
        if (Expr const *cap = iterationCap(cond, body)) {
            cap = cap->IgnoreParenImpCasts();
            if (!cap->isValueDependent())
                if (auto v = cap->getIntegerConstantExpr(ctx_))
                    return Poly::constant(std::max<long>(v->getSExtValue(), 1));
            return Poly::symbol(symbols_.print(cap));
        }
        return Poly::symbol(placeholder(loop));
    }

    // the iteration count of a loop without a known size
    std::string placeholder(Stmt const *loop) const {
        return "iter@" + std::to_string(ctx_.getSourceManager().getPresumedLineNumber(loop->getBeginLoc()));
    }
};

} // namespace csa
