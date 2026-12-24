// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// How often loops run: loop sizes, partitions of sparse structures and iteration caps.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"
#include "clang/Basic/SourceManager.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

export module csa.loops;

import csa.polynomial;
import csa.symbols;
import csa.changes;
import csa.ranges;
import csa.counters;

using namespace clang;

namespace csa {

namespace {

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

} // namespace

// stands for the loop around the call of a function, in the cost of that function (see LoopNest::closeOverCaller)
constexpr LoopId callerLoop{0};

// One loop: how often it runs, and what the loops and calls inside it need to know about it.
export struct Loop {
    LoopId id;
    Poly iterations;
    ValueDecl const *variable = nullptr;    // the loop variable, if it declares one
    std::optional<Name> range = {};         // what `variable` is an element of, or an iterator over
    std::optional<LoopId> partitionOf = {}; // set if this loop walks a partition of that enclosing loop
    Stmt const *body = nullptr;             // what uses `variable`, if it is an element
    bool passesOnce = true;                 // whether each element is passed (about) once, unlike in a sort
};

// The loops around the statement being analyzed. A loop whose bound depends on an enclosing loop variable walks a
// partition of some sequence (e.g. the rows of a sparse matrix): over all iterations of the enclosing loop it visits
// each element once, which is linear in the total, not a product. Its size is a `part` that is open over the enclosing
// loop, which csa::repeat turns into a total when that loop is left.
export class LoopNest {
  public:
    // `partitioned`: see Options::partitioned
    LoopNest(ASTContext const &ctx, Symbols &symbols, std::vector<std::string> const &partitioned)
        : ctx_(ctx), symbols_(symbols), partitioned_(partitioned), signs_(symbols) {}

    Signs &signs() { return signs_; }

    // Describe a loop inside the current nest. It only becomes part of the nest with enter().
    Loop describe(ForStmt const *f) {
        LoopParts const parts{f->getInit(), f->getCond(), f->getInc(), f->getBody()};
        auto const count = findCount(parts, symbols_, ctx_);
        Loop loop = describe(f, count);
        if (auto const *decls = dyn_cast_or_null<DeclStmt>(f->getInit())) {
            if (decls->isSingleDecl())
                loop.variable = dyn_cast<VarDecl>(decls->getSingleDecl());
            else if (count && std::ranges::contains(decls->decls(), count->counter))
                loop.variable = count->counter;
        }
        if (count && count->container && loop.variable == count->counter) { // it is at one element after another
            loop.range = symbols_.name(count->container);
            loop.body = f->getBody();
        }
        return loop;
    }

    Loop describe(CXXForRangeStmt const *f) {
        auto const *looped = withoutCopies(f->getRangeInit());
        // an object is itself, also if it looks like an iterator because its type is not known yet
        auto const *ref = dyn_cast<DeclRefExpr>(looped);
        bool const isObject = ref && !ref->getDecl()->getType()->isReferenceType();
        Range range = isObject ? Range{SizeKind::count, looped} : describeRange(looped);
        range.fixedCount = fixedCount(f->getRangeInit(), ctx_);
        Size size =
            addsTo(range.what, f->getBody(), symbols_) ? Size{placeholder(f)} : sizeOf(range, PartRule::mentioned);
        Name name = symbols_.name(range.what);
        if (!isa<DecompositionDecl>(f->getLoopVariable()))
            symbols_.setElementOf(f->getLoopVariable(), name);
        return {idOf(f), std::move(size.value), f->getLoopVariable(), std::move(name), size.partitionOf, f->getBody()};
    }

    Loop describe(WhileStmt const *w) {
        return describe(w, findCount({.cond = w->getCond(), .body = w->getBody()}, symbols_, ctx_));
    }
    Loop describe(DoStmt const *w) {
        return describe(w, findCount({.cond = w->getCond(), .body = w->getBody()}, symbols_, ctx_));
    }

    // An algorithm that calls something `callsPerElement` times for every element of `range`. `element` is the
    // parameter that receives the element, if each element is passed once; otherwise it does not walk the parts of
    // anything.
    Loop describeAlgorithm(Expr const *call, Range const &range, Poly const &callsPerElement,
                           ParmVarDecl const *element) {
        Size size = sizeOf(range, PartRule::element);
        Name name = symbols_.name(range.what);
        if (element)
            symbols_.setElementOf(element, name);
        auto const *lambda = element ? dyn_cast<FunctionDecl>(element->getDeclContext()) : nullptr;
        Stmt const *body = lambda ? lambda->getBody() : nullptr;
        bool const passesOnce = callsPerElement.terms == Poly::constant(1).terms;
        return {idOf(call), size.value * callsPerElement, element, std::move(name), size.partitionOf, body, passesOnce};
    }

    // an algorithm over a range that is not known
    Loop describeAlgorithm(Expr const *call) { return {idOf(call), Poly::symbol(Symbol{SizeKind::count, {"range"}})}; }

    // Restores the nest as it was, at the end of the scope that it is created in.
    class [[nodiscard]] Scope {
      public:
        Scope(Scope const &) = delete;
        Scope &operator=(Scope const &) = delete;
        ~Scope() {
            nest_.enclosing_.erase(nest_.enclosing_.begin() + size_, nest_.enclosing_.end());
            nest_.functionStart_ = functionStart_;
            nest_.signs_.setFunction(function_);
        }

      private:
        friend LoopNest;
        // enters `loop`
        Scope(LoopNest &nest, Loop loop)
            : nest_(nest), size_(static_cast<std::ptrdiff_t>(nest.enclosing_.size())),
              functionStart_(nest.functionStart_), function_(nest.signs_.function()) {
            nest_.enclosing_.push_back(std::move(loop));
        }
        Scope(LoopNest &nest, FunctionDecl const *function)
            : nest_(nest), size_(static_cast<std::ptrdiff_t>(nest.enclosing_.size())),
              functionStart_(nest.functionStart_), function_(nest.signs_.setFunction(function)) {
            nest_.functionStart_ = size_;
        }
        LoopNest &nest_;
        std::ptrdiff_t size_; // of the nest around the scope
        std::size_t functionStart_;
        FunctionDecl const *function_;
    };

    // what is analyzed until the end of the scope is inside `loop`
    Scope enter(Loop loop) { return {*this, std::move(loop)}; }
    // what is analyzed until the end of the scope is the body of `function`
    Scope enterFunction(FunctionDecl const *function) { return {*this, function}; }

    struct Size {
        Poly value;
        std::optional<LoopId> partitionOf = {}; // the enclosing loop that a part belongs to, if it is one
    };

    // when something that depends on the variable of an enclosing loop is taken for the part that belongs to it
    enum class PartRule {
        element,   // if it is (in) an element of the range that the loop walks: every element is a part of its own
        mentioned, // if the variable occurs in it at all, as in `indptr[row + 1]`
    };

    // the iteration count of a loop without a known size
    Poly placeholder(Stmt const *loop) const {
        auto const line = ctx_.getSourceManager().getPresumedLineNumber(loop->getBeginLoc());
        Name name{.text = std::format("{}", line), .place = symbols_.place(loop->getSourceRange())};
        return Poly::symbol(Symbol{SizeKind::iterations, std::move(name)});
    }

    // The size of `range` inside the current nest. This is the one place that decides whether that is a part of
    // something, for loops, algorithms and arguments alike.
    Size sizeOf(Range const &range, PartRule rule) {
        if (auto const strings = concatenated(range.what)) {
            Combined all;
            Poly value;
            for (auto const *string : *strings)
                value += all.add(sizeOf(describeRange(string), rule));
            return {strings->empty() ? Poly::constant(1) : std::move(value), all.partitionOf()};
        }
        ValueDecl const *via = nullptr;
        std::optional<std::size_t> outer;
        if (rule == PartRule::mentioned)
            outer = mentionsEnclosing(range.what, &via);
        else
            outer = elementOfEnclosing(range.what, &via);
        Name name = symbols_.name(range.what);
        if (outer && enclosing_[*outer].body) // an element that is changed is no longer the one of the range
            if (auto const *root = rootVariable(range.what);
                root && (via ? root == via : root == enclosing_[*outer].variable) &&
                mayChange(Symbol{range.kind, name}, root, enclosing_[*outer].body))
                outer.reset();
        if (range.fixedCount) // it is still a part: what is in its elements adds up to the total
            return {Poly::constant(*range.fixedCount), outer ? std::optional(enclosing_[*outer].id) : std::nullopt};
        if (outer)
            return {Poly::symbol(part(*outer, partName(range.what, *outer, via))), enclosing_[*outer].id};
        if (rule == PartRule::mentioned)
            for (auto const &hint : partitioned_)
                if (name.text.contains(hint)) { // which loop the parts belong to is not known: assume the nearest one
                    Symbol const size = closeOverCaller({SizeKind::part, std::move(name), callerLoop});
                    return {Poly::symbol(size), size.openOver()};
                }
        return {Poly::symbol(Symbol{range.kind, std::move(name)})};
    }

    // the size of the element that the innermost loop is at, if that is a range-for
    std::optional<Poly> sizeOfElement() const {
        auto const *variable = enclosing_.empty() ? nullptr : dyn_cast_or_null<VarDecl>(enclosing_.back().variable);
        if (!variable || !variable->isCXXForRangeDecl() || !enclosing_.back().range)
            return std::nullopt;
        return Poly::symbol(part(enclosing_.size() - 1, *enclosing_.back().range));
    }

    // A size in the cost of a function that is called here. A part that is open over whatever loop the function is
    // called in, is open over the innermost loop here. If that comes back to its elements, as a sort does, the parts do
    // not add up to the total: each time it is at most the largest part.
    Symbol closeOverCaller(Symbol const &size) const {
        if (size.openOver() != callerLoop || enclosing_.size() == functionStart_)
            return size;
        Loop const &loop = enclosing_.back();
        if (loop.passesOnce)
            return size.as(size.kind(), loop.id);
        return size.as(size.kind() == SizeKind::part ? SizeKind::max : size.kind(), std::nullopt);
    }

  private:
    // Several sizes that are used together. They are a part only if all of them are part of the same thing: a loop to
    // `n + a[i]` does more than that.
    class Combined {
      public:
        Poly add(Size size) {
            partitionOf_.insert(size.partitionOf);
            return std::move(size.value);
        }
        std::optional<LoopId> partitionOf() const {
            return partitionOf_.size() == 1 ? *partitionOf_.begin() : std::nullopt;
        }

      private:
        std::set<std::optional<LoopId>> partitionOf_;
    };

    ASTContext const &ctx_;
    Symbols &symbols_;
    std::vector<std::string> const &partitioned_;
    std::vector<Loop> enclosing_;
    Signs signs_;
    std::size_t functionStart_ = 0;      // the first of `enclosing_` that is in the current function
    std::map<Stmt const *, LoopId> ids_; // also of calls to algorithms

    // the same loop has the same id each time it is analyzed (a lambda body can be analyzed more than once)
    LoopId idOf(Stmt const *loop) {
        return ids_.try_emplace(loop, LoopId{static_cast<int>(ids_.size()) + 1}).first->second;
    }

    // the innermost enclosing loop whose variable occurs in `e`, if any. A structured binding (`auto [a, b] : range`)
    // refers to its loop variable too; `via` then receives that binding.
    std::optional<std::size_t> mentionsEnclosing(Stmt const *e, ValueDecl const **via) const {
        for (std::size_t i = enclosing_.size(); i-- > 0;)
            if (references(e, enclosing_[i].variable, via))
                return i;
        return std::nullopt;
    }

    // the enclosing range-for whose variable, or a structured binding of it, `e` is or selects something from, if any
    std::optional<std::size_t> elementOfEnclosing(Expr const *e, ValueDecl const **via) const {
        auto const *root = rootVariable(e);
        if (!root)
            return std::nullopt;
        auto const *binding = dyn_cast<BindingDecl>(root);
        for (std::size_t i = enclosing_.size(); i-- > 0;)
            if (auto const &loop = enclosing_[i];
                loop.range && loop.variable == (binding ? binding->getDecomposedDecl() : root)) {
                *via = binding;
                return i;
            }
        return std::nullopt;
    }

    // What the parts are parts of, for a range, bound or argument `e` that depends on the enclosing loop `outer`. It is
    // named after the structured binding if there is one (`load_gens` in `auto [bus, load_gens]`). The variable of a
    // range-for itself (`for (x : group)`) is a part of the enclosing range; something derived from a loop variable
    // (`indptr[g + 1]`, `regulators.get_element_range(i)`) is a part of the container it comes from, which names it.
    Name partName(Expr const *e, std::size_t outer, ValueDecl const *via) {
        if (via)
            return symbols_.name(via);
        if (auto const &range = enclosing_[outer].range) {
            Expr const *element = e->IgnoreParenImpCasts();
            if (auto const *op = dyn_cast<CXXOperatorCallExpr>(element);
                (op && (op->getOperator() == OO_Star || op->getOperator() == OO_Arrow)) || isa<UnaryOperator>(element))
                element = selectedFrom(element); // what an iterator is at
            if (element && isa<DeclRefExpr>(element->IgnoreParenImpCasts()))
                return *range;
        }
        return symbols_.name(e);
    }

    // The size of the part of `whole` that belongs to the current iteration of the enclosing loop `outer`. Inside a
    // loop that already walks such parts (e.g. a row of a sparse matrix within a row), it is at most the largest part:
    // over all parts that is total(X) * max(X).
    Symbol part(std::size_t outer, Name whole) const {
        LoopId const loop = enclosing_[outer].id;
        for (std::size_t i = outer + 1; i < enclosing_.size(); ++i)
            if (enclosing_[i].partitionOf == loop)
                return {SizeKind::max, std::move(whole)};
        return {SizeKind::part, std::move(whole), loop};
    }

    // a loop with the size of what it counts up to, or else a placeholder named after the line
    Loop describe(Stmt const *loop, std::optional<Count> const &count) {
        if (!count)
            return {idOf(loop), placeholder(loop)};
        Size size = sizeOf(*count);
        return {.id = idOf(loop), .iterations = std::move(size.value), .partitionOf = size.partitionOf};
    }

    // How often a loop runs that counts. A product with a part is not a part.
    Size sizeOf(Count const &count) {
        if (count.container)
            return sizeOf(Range{SizeKind::count, count.container}, PartRule::mentioned);
        Combined all;
        Poly value = sizeOfDistance(
            count.starts, count.bound, ctx_,
            [&](Range const &range) { return all.add(sizeOf(range, PartRule::mentioned)); }, signs_);
        bool const isSum = std::ranges::all_of(
            value.terms, [](auto const &term) { return term.first.size() == 1 && term.first.begin()->second == 1; });
        return {std::move(value), isSum ? all.partitionOf() : std::nullopt};
    }
};

} // namespace csa
