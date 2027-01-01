// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// How often loops run: loop sizes, partitions of sparse structures and iteration caps.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/ASTLambda.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"
#include "clang/Basic/SourceLocation.h"
#include "clang/Basic/SourceManager.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <map>
#include <memory>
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
import csa.partitions;
import csa.index_ranges;

using namespace clang;

namespace csa {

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
    Visits visits = Visits::unknown;        // what `variable` is in each iteration
    std::optional<Poly> most = {};          // the size of `variable`, if it is a number and that is known
    bool isLeastKnown = false;              // whether `most` is also the most of what is below zero
    bool isApart = false;                   // if this loop walks a partition: whether it never walks the same again
    Stmt const *code = nullptr;             // all of it
};

// The loops around the statement being analyzed. A loop whose bound is proven to be stored in another element for each
// iteration of an enclosing loop (see csa.partitions) walks a partition of some sequence (e.g. the rows of a sparse
// matrix): over all iterations of the enclosing loop it visits each element once, which is linear in the total, not a
// product. Its size is a `part` that is open over the enclosing loop, which csa::repeat turns into a total when that
// loop is left. Any other bound that depends on an enclosing loop variable is multiplied, with the most that it can be.
export class LoopNest {
  public:
    // `partitioned`: see Options::partitioned
    LoopNest(ASTContext const &ctx, Symbols &symbols, std::vector<std::string> const &partitioned)
        : ctx_(ctx), symbols_(symbols), partitioned_(partitioned), signs_(symbols, changes_) {}

    Signs &signs() { return signs_; }
    Changes &changes() { return changes_; }

    // Describe a loop inside the current nest. It only becomes part of the nest with enter().
    Loop describe(ForStmt const *f) {
        LoopParts const parts{f->getInit(), f->getCond(), f->getInc(), f->getBody()};
        auto const count = findCount(parts, symbols_, ctx_, changes_);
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
        if (auto const *walker = loop.variable ? nullptr : walkerOf(parts, count)) { // EXPERIMENT
            loop.variable = walker;
            loop.range = count && count->container && count->counter == walker ? symbols_.name(count->container)
                                                                               : symbols_.name(walker);
            loop.body = f->getBody();
            loop.visits = Visits::places;
            loop.code = f;
            return loop;
        }
        if (auto const *counter = dyn_cast_or_null<VarDecl>(loop.variable)) {
            auto const course = courseOf(counter, parts, count, ctx_);
            QualType const type = counter->getType().getNonReferenceType();
            bool const isPlace = (count && count->container) || type->isPointerType() || type->isRecordType();
            if (course.isOnce && !isPlace)
                loop.visits = Visits::numbers;
            else if (course.isOnce && visitsOf(type) == Visits::elements)
                loop.visits = Visits::places;
            if (course.most) {
                loop.most = mostOf(course.most, course.from);
                loop.isLeastKnown = course.isLeastKnown;
            }
        }
        loop.code = f;
        return loop;
    }

    Loop describe(CXXForRangeStmt const *f) {
        auto const *looped = withoutCopies(f->getRangeInit());
        // an object is itself, also if it looks like an iterator because its type is not known yet
        auto const *ref = dyn_cast<DeclRefExpr>(looped);
        bool const isObject = ref && !ref->getDecl()->getType()->isReferenceType();
        Range range = isObject ? Range{SizeKind::count, looped} : describeRange(looped, changes_);
        range.fixedCount = fixedCount(f->getRangeInit(), ctx_);
        if (!range.fixedCount)
            range.fixedCount = mostNumbers(looped);
        Size size = addsTo(range.what, f->getBody(), symbols_) ? Size{placeholder(f)}
                                                               : sizeOf(range, PartRule::mentioned, f->getBody());
        Name name = symbols_.name(range.what);
        if (!isa<DecompositionDecl>(f->getLoopVariable()))
            symbols_.setElementOf(f->getLoopVariable(), name);
        bool const isKept = !changes_.mayChange(Place{.variable = f->getLoopVariable()}, f->getBody(), f->getBody());
        auto const most = isKept && mostNumbers(looped) ? std::optional(size.value) : std::nullopt;
        return {.id = idOf(f),
                .iterations = std::move(size.value),
                .variable = f->getLoopVariable(),
                .range = std::move(name),
                .partitionOf = size.partitionOf,
                .body = f->getBody(),
                .visits = visitsOf(f->getRangeInit()->getType()),
                .most = most,
                .isLeastKnown = most.has_value(),
                .isApart = size.isApart,
                .code = f};
    }

    Loop describe(WhileStmt const *w) {
        return describe(w, findCount({.cond = w->getCond(), .body = w->getBody()}, symbols_, ctx_, changes_));
    }
    Loop describe(DoStmt const *w) {
        return describe(w, findCount({.cond = w->getCond(), .body = w->getBody()}, symbols_, ctx_, changes_));
    }

    // An algorithm that calls something `callsPerElement` times for every element of `range`. `element` is the
    // parameter that receives the element, if each element is passed once; otherwise it does not walk the parts of
    // anything.
    Loop describeAlgorithm(Expr const *call, Range const &range, Poly const &callsPerElement,
                           ParmVarDecl const *element) {
        Size const size = sizeOf(range, PartRule::element);
        Name name = symbols_.name(range.what);
        if (element)
            symbols_.setElementOf(element, name);
        auto const *lambda = element ? dyn_cast<FunctionDecl>(element->getDeclContext()) : nullptr;
        Stmt const *body = lambda ? lambda->getBody() : nullptr;
        bool const passesOnce = callsPerElement.terms == Poly::constant(1).terms;
        return {.id = idOf(call),
                .iterations = size.value * callsPerElement,
                .variable = element,
                .range = std::move(name),
                .partitionOf = size.partitionOf,
                .body = body,
                .passesOnce = passesOnce,
                .visits = visitsOf(range.what->getType()),
                .isApart = size.isApart,
                .code = body};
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
        Poly value = {};
        std::optional<LoopId> partitionOf = {}; // the enclosing loop that a part belongs to, if it is one
        bool isKnown = true;                    // or else `value` means nothing
        bool isApart = false;                   // see Loop::isApart
    };

    // where to look for a part that belongs to an iteration of an enclosing loop
    enum class PartRule {
        element,   // only what is (in) an element of the range that the loop walks
        mentioned, // anything in which the variable occurs, as in `indptr[row + 1]`. This is for the bounds of loops
    };

    // the iteration count of a loop without a known size
    Poly placeholder(Stmt const *loop) const {
        auto const line = ctx_.getSourceManager().getPresumedLineNumber(loop->getBeginLoc());
        Name name{.text = std::format("{}", line), .place = symbols_.place(loop->getSourceRange())};
        return Poly::symbol(Symbol{SizeKind::iterations, std::move(name)});
    }

    // whether `e` is an element that an enclosing loop has a variable for, or selects something from it
    bool isElement(Expr const *e) const {
        ValueDecl const *via = nullptr;
        return elementOfEnclosing(e, &via).has_value();
    }

    // The size of `range` inside the current nest. This is the one place that decides whether that is a part of
    // something, for loops, algorithms and arguments alike. It is always known for PartRule::element and for a
    // container. `body`: of the loop that goes through the range, if it is one that only looks at it at the start.
    Size sizeOf(Range const &range, PartRule rule, Stmt const *body = nullptr) {
        if (auto const strings = concatenated(range.what)) {
            Combined all;
            Poly value;
            for (auto const *string : *strings)
                value += all.add(sizeOf(describeRange(string, changes_), rule));
            return {strings->empty() ? Poly::constant(1) : std::move(value), all.partitionOf()};
        }
        ValueDecl const *via = nullptr;
        std::optional<std::size_t> outer;
        if (rule == PartRule::mentioned)
            outer = mentionsEnclosing(range.what, &via);
        else
            outer = elementOfEnclosing(range.what, &via);
        Name name = symbols_.name(range.what);
        auto const mentioned = outer;
        bool isApart = true;
        if (outer && isHinted(name)) {
            if (auto const *root =
                    rootVariable(range.what); // an element that is changed is no longer that of the range
                root && enclosing_[*outer].body && (via ? root == via : root == enclosing_[*outer].variable) &&
                mayChange(Symbol{range.kind, name}, root, enclosing_[*outer].body))
                outer.reset();
        } else if (outer) {
            Walk walk = walkOf(*outer);
            if (body && *outer + 1 == enclosing_.size())
                walk.startsOnce(body);
            Part const found = walk.partOf(range);
            isApart = found == Part::apart;
            if (found == Part::none)
                outer.reset();
        }
        if (range.fixedCount) // it is still a part: what is in its elements adds up to the total
            return {.value = Poly::constant(*range.fixedCount),
                    .partitionOf = outer ? std::optional(enclosing_[*outer].id) : std::nullopt,
                    .isApart = isApart};
        if (outer)
            return {.value = Poly::symbol(part(*outer, partName(range.what, *outer, via))),
                    .partitionOf = enclosing_[*outer].id,
                    .isApart = isApart};
        if (rule == PartRule::mentioned &&
            isHinted(name)) { // which loop the parts belong to is not known: assume the nearest
            Symbol const size = closeOverCaller({SizeKind::part, std::move(name), callerLoop});
            return {Poly::symbol(size), size.openOver()};
        }
        if (mentioned && rule == PartRule::mentioned && range.kind == SizeKind::plain)
            return sizeOfComputed(range.what, *mentioned, std::move(name));
        return {Poly::symbol(Symbol{range.kind, std::move(name)})};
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
    mutable Changes changes_;
    mutable std::map<ParmVarDecl const *, std::set<SourceLocation>> reads_; // see readsOf
    std::vector<Loop> enclosing_;
    Signs signs_;
    std::size_t functionStart_ = 0;      // the first of `enclosing_` that is in the current function
    std::map<Stmt const *, LoopId> ids_; // also of calls to algorithms

    // EXPERIMENT: An iterator from before the loop that is at another element in every iteration, or null. Nothing else
    // in the loop may write anything by another name: that could be the same elements.
    VarDecl const *walkerOf(LoopParts const &loop, std::optional<Count> const &count) {
        std::vector<Expr const *> steps{loop.inc};
        while (!steps.empty()) {
            Expr const *step = steps.back();
            steps.pop_back();
            if (!step)
                continue;
            step = step->IgnoreImplicit()->IgnoreParenImpCasts();
            Expr const *moved = nullptr;
            if (auto const *comma = dyn_cast<BinaryOperator>(step); comma && comma->getOpcode() == BO_Comma)
                steps.insert(steps.end(), {comma->getRHS(), comma->getLHS()});
            else if (auto const *unary = dyn_cast<UnaryOperator>(step); unary && unary->isIncrementDecrementOp())
                moved = unary->getSubExpr();
            else if (auto const *op = dyn_cast<CXXOperatorCallExpr>(step);
                     op && (op->getOperator() == OO_PlusPlus || op->getOperator() == OO_MinusMinus))
                moved = op->getArg(0);
            else if (op && op->getOperator() == OO_Comma)
                steps.insert(steps.end(), {op->getArg(1), op->getArg(0)});
            auto const *ref = moved ? dyn_cast<DeclRefExpr>(moved->IgnoreParenImpCasts()) : nullptr;
            auto const *variable = ref ? dyn_cast<VarDecl>(ref->getDecl()) : nullptr;
            FunctionDecl const *def = nullptr;
            if (!variable || !owner(variable) || owner(variable)->isDependentContext() ||
                variable->getType()->isReferenceType() || isContainer(variable->getType()) ||
                visitsOf(variable->getType()) != Visits::elements || !owner(variable)->hasBody(def))
                continue;
            if (courseOf(variable, loop, count, ctx_).isOnce &&
                std::ranges::none_of(loop.repeated(), [&](Stmt const *part) {
                    return part && changes_.mayChangeByOthers(variable, part, def->getBody());
                }))
                return variable;
        }
        return nullptr;
    }

    // the same loop has the same id each time it is analyzed (a lambda body can be analyzed more than once)
    LoopId idOf(Stmt const *loop) {
        return ids_.try_emplace(loop, LoopId{static_cast<int>(ids_.size()) + 1}).first->second;
    }

    // The most numbers in `iota(0, 3)`, or in a range class with these ends, if that is a constant. The end can also be
    // the number of a loop around it for which that is so, and the start can vary, see isVariableStart.
    std::optional<long> mostNumbers(Expr const *range) const {
        auto const call = standardCall(range);
        auto const ends = call && call->name == "iota" && call->arguments.size() == 2
                              ? std::optional(Ends{call->arguments[0], call->arguments[1]})
                              : endsOf(range);
        if (!ends || !ends->first->getType()->isIntegerType() || !ends->second->getType()->isIntegerType())
            return std::nullopt;
        auto const fixed = fixedNumber(ends->second, ctx_);
        if (!isNatural(ends->first) && !(fixed && isVariableStart(ends->first)))
            return std::nullopt;
        if (fixed)
            return fixed;
        auto const *ref = dyn_cast<DeclRefExpr>(ends->second->IgnoreParenImpCasts());
        return ref ? mostAround(ref->getDecl()) : std::nullopt;
    }

    // the most that the number `variable` of a loop around can be, if that is a constant and it is never below zero
    std::optional<long> mostAround(ValueDecl const *variable) const {
        auto const around = std::ranges::find(enclosing_, variable, &Loop::variable);
        if (around == enclosing_.end() || !around->most || !around->isLeastKnown)
            return std::nullopt;
        auto const &terms = around->most->terms;
        return terms.empty() || (terms.size() == 1 && terms.begin()->first.empty())
                   ? std::optional(terms.empty() ? 1L : static_cast<long>(terms.begin()->second))
                   : std::nullopt;
    }

    // whether `e` is a constant that is not negative
    bool isNatural(Expr const *e) const {
        auto const value = e->isValueDependent() ? std::nullopt : e->getIntegerConstantExpr(ctx_);
        return value && !value->isNegative();
    }

    // Whether `e` is `s`, `s + 1` or `1 + s` for the number `s` of a loop around it that runs a constant number of
    // times, or for a parameter that the function only reads: that is taken as not negative, as in any loop.
    bool isVariableStart(Expr const *e) const {
        e = e->IgnoreParenImpCasts();
        if (auto const *sum = dyn_cast<BinaryOperator>(e); sum && sum->getOpcode() == BO_Add)
            e = (isNatural(sum->getRHS())   ? sum->getLHS()
                 : isNatural(sum->getLHS()) ? sum->getRHS()
                                            : sum)
                    ->IgnoreParenImpCasts();
        auto const *ref = dyn_cast<DeclRefExpr>(e);
        auto const *variable = ref ? dyn_cast<VarDecl>(ref->getDecl()) : nullptr;
        if (!variable || !variable->getType()->isIntegerType() || variable->getDeclContext() != signs_.function() ||
            ref->refersToEnclosingVariableOrCapture() || isLambdaCallOperator(signs_.function()))
            return false;
        if (auto const *parameter = dyn_cast<ParmVarDecl>(variable)) {
            auto const [reads, isNew] = reads_.try_emplace(parameter);
            if (isNew)
                reads->second = readsOf(parameter);
            return reads->second.contains(ref->getLocation());
        }
        return variable->isCXXForRangeDecl() && variable->getType().isConstQualified() && mostAround(variable);
    }

    bool isHinted(Name const &name) const {
        return std::ranges::any_of(partitioned_, [&](auto const &hint) { return name.text.contains(hint); });
    }

    // what csa.partitions has to know about an enclosing loop
    Walk walkOf(std::size_t loop) const {
        Loop const &walked = enclosing_[loop];
        std::shared_ptr<Walk const> around;
        if (walked.partitionOf)
            for (std::size_t i = loop; i-- > 0 && !around;)
                if (enclosing_[i].id == *walked.partitionOf)
                    around = std::make_shared<Walk const>(walkOf(i));
        return {walked.variable, walked.visits, walked.code, walked.isApart, std::move(around), changes_};
    }

    // The size of the number `e`, for what starts at one of `from` and can become as large as that. A stored number is
    // then not a part: a row ends at a much larger number than it has elements.
    std::optional<Poly> mostOf(Expr const *e, std::vector<Expr const *> const &from = {}) {
        bool isKnown = true;
        auto const sizeOfNumber = [&](Range const &range) {
            Size size = sizeOf(range, PartRule::mentioned);
            isKnown = isKnown && size.isKnown;
            return size.partitionOf && range.kind == SizeKind::plain
                       ? Poly::symbol(Symbol{SizeKind::plain, symbols_.name(range.what)})
                       : std::move(size.value);
        };
        Poly result = sizeOfDistance(from, e, ctx_, sizeOfNumber, signs_);
        return isKnown ? std::optional(std::move(result)) : std::nullopt;
    }

    // The most that a number can be that depends on the variable of the enclosing loop `outer`, but is not a part. An
    // element of a container has a name, which stands for the largest one.
    Size sizeOfComputed(Expr const *e, std::size_t outer, Name name) {
        Loop const &loop = enclosing_[outer];
        auto const *ref = dyn_cast<DeclRefExpr>(e->IgnoreParenImpCasts());
        if (ref && ref->getDecl() == loop.variable && loop.visits != Visits::elements)
            // it is negated if what matters is how far it is below zero
            return loop.most && (loop.isLeastKnown || !signs_.isNegated(loop.variable)) ? Size{*loop.most}
                                                                                        : Size{.isKnown = false};
        auto const isNumber = [](Expr const *argument) { // and not a function that compares
            return argument->getType()->isArithmeticType() || argument->isTypeDependent();
        };
        if (auto const call = standardCall(e); call && call->name == "min" && call->arguments.size() == 2 &&
                                               std::ranges::all_of(call->arguments, isNumber))
            for (auto const *argument : call->arguments)
                if (!mentionsEnclosing(argument, nullptr))
                    if (auto most = mostOf(argument))
                        return {*std::move(most)};
        if (walkOf(outer).isStored(e))
            return {Poly::symbol(Symbol{SizeKind::plain, std::move(name)})};
        return {.isKnown = false};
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
        if (!size.isKnown)
            return {.id = idOf(loop), .iterations = placeholder(loop)};
        return {.id = idOf(loop),
                .iterations = std::move(size.value),
                .partitionOf = size.partitionOf,
                .isApart = size.isApart};
    }

    // How often a loop runs that counts. A product with a part is not a part.
    Size sizeOf(Count const &count) {
        if (count.container)
            return sizeOf(Range{SizeKind::count, count.container}, PartRule::mentioned);
        auto const outer = mentionsEnclosing(count.bound, nullptr);
        if (outer && count.firstPlace) // `data + row[i]` to `data + row[i + 1]`
            if (Part const found = walkOf(*outer).partBetween(count.firstPlace, count.bound); found != Part::none)
                return {.value = Poly::symbol(part(*outer, symbols_.name(count.bound))),
                        .partitionOf = enclosing_[*outer].id,
                        .isApart = found == Part::apart};
        Combined all;
        bool isKnown = true;
        auto const sizeOfPart = [&](Range const &range) {
            Size size = sizeOf(range, PartRule::mentioned);
            isKnown = isKnown && size.isKnown;
            return all.add(std::move(size));
        };
        Poly value = sizeOfDistance(count.starts, count.bound, ctx_, sizeOfPart, signs_);
        bool const isSum = std::ranges::all_of(
            value.terms, [](auto const &term) { return term.first.size() == 1 && term.first.begin()->second == 1; });
        bool const isApart =
            outer && (isHinted(symbols_.name(count.bound)) ||
                      (count.starts.size() == 1 && walkOf(*outer).areEnds(count.starts.front(), count.bound)));
        return {std::move(value), isSum ? all.partitionOf() : std::nullopt, isKnown, isApart};
    }
};

} // namespace csa
