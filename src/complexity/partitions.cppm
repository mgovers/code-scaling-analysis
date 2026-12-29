// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Whether the iterations of a loop each get a part of their own: rows of a sparse structure, for example, of which the
// sizes add up to a total. This only lists what is proven to be one. The proof has two halves: the loop never comes
// back to the same place, and what belongs to the iteration is stored at that place, instead of computed from it.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"
#include "llvm/ADT/FoldingSet.h"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <utility>

export module csa.partitions;

import csa.symbols;
import csa.changes;
import csa.ranges;
import csa.index_ranges;

using namespace clang;

namespace csa {

// whether `variable` occurs in `e`. A structured binding refers to its variable too; `via` then receives that binding.
export bool references(Stmt const *e, ValueDecl const *variable, ValueDecl const **via = nullptr) {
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

// what the variable of a loop is in each iteration
export enum class Visits {
    unknown,   // anything, also what it was before
    numbers,   // another number
    positions, // another number, which starts at zero again if the loop is run again
    elements,  // another element of a container
    places,    // a pointer or iterator to another element
};

// What a loop over a range of this type gets, or one with an iterator of this type. Views and iterators that are not
// listed can compute what they give, or give the same element more than once, such as `std::views::repeat`. `binding`:
// for which one of `auto [a, b]`, if that matters.
export Visits visitsOf(QualType type, std::optional<unsigned> binding = {}, int depth = 0) {
    type = type.getNonReferenceType();
    // in a template that is not instantiated; its result is marked as incomplete
    if (type->isDependentType() || type->isArrayType() || type->isPointerType())
        return Visits::elements;
    auto const *record = type->getAsCXXRecordDecl();
    if (!record || !record->hasDefinition() || depth > 16)
        return Visits::unknown;
    // these own their elements, or refer to an array
    if (isOneOf(record, {"vector", "array", "deque", "list", "forward_list", "span", "basic_string",
                         "basic_string_view", "initializer_list", "map", "multimap", "set", "multiset", "unordered_map",
                         "unordered_multimap", "unordered_set", "unordered_multiset"}))
        return Visits::elements;
    // the iterators of those, in libstdc++ and libc++
    if (isOneOf(record, {"__normal_iterator",       "_Deque_iterator",
                         "_List_iterator",          "_List_const_iterator",
                         "_Fwd_list_iterator",      "_Fwd_list_const_iterator",
                         "_Rb_tree_iterator",       "_Rb_tree_const_iterator",
                         "_Node_iterator",          "_Node_const_iterator",
                         "_Bit_iterator",           "_Bit_const_iterator",
                         "_Safe_iterator",          "__wrap_iter",
                         "__bounded_iter",          "__deque_iterator",
                         "__list_iterator",         "__list_const_iterator",
                         "__forward_list_iterator", "__forward_list_const_iterator",
                         "__map_iterator",          "__map_const_iterator",
                         "__tree_iterator",         "__tree_const_iterator",
                         "__hash_map_iterator",     "__hash_map_const_iterator",
                         "__hash_iterator",         "__hash_const_iterator",
                         "__bit_iterator"}))
        return Visits::elements;
    if (isOneOf(record, {"iota_view"}))
        return Visits::numbers;
    auto const *special = dyn_cast<ClassTemplateSpecializationDecl>(record);
    // these give something of each range that they are made from
    if (special && isOneOf(record, {"zip_view"})) {
        auto const views = special->getTemplateArgs()[0].pack_elements();
        return binding && *binding < views.size() ? visitsOf(views[*binding].getAsType(), {}, depth + 1)
                                                  : Visits::unknown;
    }
    if (special && isOneOf(record, {"enumerate_view"})) {
        if (!binding)
            return Visits::unknown;
        return *binding == 0 ? Visits::positions : visitsOf(special->getTemplateArgs()[0].getAsType(), {}, depth + 1);
    }
    // these leave out elements or change the order, or select a member of each
    if (special && isOneOf(record, {"ref_view", "owning_view", "filter_view", "take_view", "take_while_view",
                                    "drop_view", "drop_while_view", "reverse_view", "common_view", "as_const_view",
                                    "subrange", "reverse_iterator"}))
        return visitsOf(special->getTemplateArgs()[0].getAsType(), binding, depth + 1);
    if (special && isOneOf(record, {"elements_view"}))
        return visitsOf(special->getTemplateArgs()[0].getAsType(), {}, depth + 1);
    if (isOfLibrary(record)) { // the iterator of a view
        auto const *around = dyn_cast<CXXRecordDecl>(record->getDeclContext());
        return around ? visitsOf(around->getASTContext().getCanonicalTagType(around), {}, depth + 1) : Visits::unknown;
    }
    if (counterOf(record))
        return Visits::numbers;
    // Another class gives what its iterators do. Those have to be known without another `begin()`.
    auto const begin = record->lookup(&record->getASTContext().Idents.get("begin"));
    if (begin.empty())
        return record->getNumBases() == 1 && isContainer(record->bases_begin()->getType())
                   ? visitsOf(record->bases_begin()->getType(), binding, depth + 1)
                   : Visits::unknown;
    std::optional<Visits> result;
    for (auto const *decl : begin) {
        auto const *method = dyn_cast<CXXMethodDecl>(decl);
        if (!method || method->getReturnType()->isUndeducedType())
            return Visits::unknown;
        QualType const iterator = method->getReturnType().getNonReferenceType();
        auto const *own = iterator->getAsCXXRecordDecl();
        Visits visits = Visits::unknown;
        if (!own || isOfLibrary(own))
            visits = visitsOf(iterator, binding, depth + 1);
        else if (counterOf(own))
            visits = Visits::numbers;
        if (result.value_or(visits) != visits)
            return Visits::unknown;
        result = visits;
    }
    return result.value_or(Visits::unknown);
}

// which part of a container belongs to an iteration
export enum class Part {
    none,  // no part that is proven
    size,  // its size is stored in another element for each iteration, but two iterations can walk the same thing
    apart, // no two iterations walk the same thing either
};

// A loop, for the question what belongs to an iteration of it.
export class Walk {
  public:
    // `loop`: all of its code, or null if that is not known. `isApart`: whether the variable is never the same again in
    // the loop `around` this one that it walks the parts of, if there is one.
    Walk(ValueDecl const *variable, Visits visits, Stmt const *loop, bool isApart, std::shared_ptr<Walk const> around,
         Changes &changes)
        : variable_(variable), visits_(visits), loop_(loop), isApart_(isApart), around_(std::move(around)),
          changes_(&changes) {}

    // The loop that is looked at, inside this one, only looks at its range when it starts, once in each iteration: then
    // it does not matter what its own `body` does with the element.
    void startsOnce(Stmt const *body) { inner_ = body; }

    // The same for `range`. The size that a class gives does not have to be that of what its iterators go through.
    Part partOf(Range const &range) const {
        auto const *callee = range.size ? dyn_cast_or_null<CXXMethodDecl>(range.size->getDirectCallee()) : nullptr;
        bool const isOwn = callee && !isOfLibrary(callee->getParent());
        if (isOwn && (returned(callee) || endsOf(range.what)))
            return partOf(range.size);
        return partOf(range.what, range.isPointee);
    }

    // What belongs to an iteration, for the range or number `e`. All sizes together are at most what is in the
    // container that they are stored in, by the definition of `total`. `isPointee`: it is what `e` points to.
    Part partOf(Expr const *e, bool isPointee = false) const {
        if (!keepsSizes(e) || isOnlyBase(e))
            return Part::none;
        if (auto const ends = endsOf(e))
            return partBetween(ends->first, ends->second);
        e = withoutCopies(e);
        if (auto const *call = dyn_cast<CallExpr>(e))
            if (Part const part = partOfCall(call); part != Part::none)
                return part;
        if (auto const *cast = dyn_cast<ExplicitCastExpr>(e))
            return cast->getType()->isIntegerType() ||
                           (isView(cast->getType()) && csa::visitsOf(cast->getType()) == Visits::elements)
                       ? partOf(cast->getSubExpr())
                       : Part::none;
        if (auto const difference = operands(e, BO_Sub); difference && e->getType()->isIntegerType())
            return std::min(partOf(difference->first), partOf(difference->second));
        auto found = placeOf(e);
        if (found && isPointee)
            found->step("*");
        if (!found || !found->isAnother)
            return Part::none;
        QualType const type = e->getType().getNonReferenceType();
        found->place.isContainer = isPointee || !type->isArithmeticType();
        if (auto const *member = walkedMember(type->getAsCXXRecordDecl()); member && !isPointee)
            found->step(member->getNameAsString());
        if (!type->isDependentType() && !isKept(found->place))
            return Part::none;
        return csa::visitsOf(type) == Visits::numbers ? Part::size : Part::apart;
    }

    // what is between the numbers, pointers or iterators `first` and `last`
    Part partBetween(Expr const *first, Expr const *last) const {
        QualType const type = last->getType().getNonReferenceType();
        QualType const from = first->getType().getNonReferenceType();
        if (type->isIntegerType() && !from->isDependentType() && !from->isIntegerType()) // `last` is how many
            return partOfLength(first, last);
        if (!type->isDependentType() && !type->isIntegerType()) {
            auto const end = pointerSum(last);
            auto const start = pointerSum(first);
            if (!end || !areSame(start ? start->first : first, end->first))
                return Part::none;
            Part const part = start ? partBetween(start->second, end->second) : partOf(end->second);
            return part == Part::apart && !(start && isUnchanged(end->first)) ? Part::size : part;
        }
        if (partOf(last) == Part::none)
            return Part::none;
        if (areEnds(first, last))
            return Part::apart;
        // a number that a range of numbers starts with can be negative, if it is not stored like the end
        auto const value =
            first->isValueDependent() ? std::nullopt : first->getIntegerConstantExpr(variable_->getASTContext());
        bool const isStart = type->isDependentType() || (value && !value->isNegative()) || partOf(first) != Part::none;
        return isStart ? Part::size : Part::none;
    }

    // the `length` elements from `first` on
    Part partOfLength(Expr const *first, Expr const *length) const {
        if (partOf(length) == Part::none)
            return Part::none;
        auto const *exact = withoutConversions(length, variable_->getASTContext());
        auto const ends = exact ? operands(exact, BO_Sub) : std::nullopt;
        auto const start = pointerSum(first);
        return start && ends && areSame(start->second, ends->second) && areEnds(ends->second, ends->first) &&
                       isUnchanged(start->first)
                   ? Part::apart
                   : Part::size;
    }

    // Whether `from` is where the previous part ends if `to` is the end of this one: `row[i]` and `row[i + 1]`. Then a
    // loop from one to the other has other numbers for each of them.
    bool areEnds(Expr const *from, Expr const *to) const {
        auto const first = subscript(withoutCopies(from));
        auto const last = subscript(withoutCopies(to));
        if (!first || !last || !areSame(first->base, last->base) || !isUnchanged(last->base) ||
            partOf(from) == Part::none || partOf(to) == Part::none)
            return false;
        auto const start = offset(first->index);
        auto const end = offset(last->index);
        return start && end && *end == *start + 1;
    }

    // Whether `e` is an element of a container, or a member of one, whichever it is. Then its name stands for the
    // largest of them. Anything else that depends on the variable is computed from it.
    bool isStored(Expr const *e) const {
        e = withoutCopies(e);
        if (isVariable(e))
            return isAnElement(visitsOf(e));
        if (!references(e, variable_))
            return isSelection(e);
        if (auto const access = subscript(e))
            return isStored(access->base);
        if (auto const *pointer = pointerIn(e)) {
            auto const sum = operands(pointer, BO_Add);
            return isStored(sum ? sum->first : pointer);
        }
        auto const *member = dyn_cast<MemberExpr>(e);
        return member && isStored(member->getBase());
    }

  private:
    ValueDecl const *variable_;
    Visits visits_;
    Stmt const *loop_;
    bool isApart_;
    std::shared_ptr<Walk const> around_;
    Changes *changes_;
    Stmt const *inner_ = nullptr; // see startsOnce
    // in a function that is called in the loop, that call: its parameters stand for the arguments
    Walk const *caller_ = nullptr;
    CallExpr const *call_ = nullptr;
    int depth_ = 0;

    struct Subscript {
        Expr const *base;
        Expr const *index;
    };

    struct Found {
        Place place;
        bool isAnother = false; // in each iteration

        void step(std::string name) {
            isAnother = isAnother || place.isCursor;
            place.steps.push_back(std::move(name));
        }
    };

    bool isVariable(Expr const *e) const {
        auto const *ref = caller_ ? nullptr : dyn_cast<DeclRefExpr>(e->IgnoreParenImpCasts());
        return ref && isVariable(ref->getDecl());
    }
    bool isVariable(ValueDecl const *decl) const {
        auto const *binding = dyn_cast<BindingDecl>(decl);
        return decl == variable_ || (binding && binding->getDecomposedDecl() == variable_);
    }

    static bool isAnElement(Visits visits) { return visits == Visits::elements || visits == Visits::places; }

    // what the variable `e` of the loop is in each iteration: `a` and `b` of `auto [a, b]` can differ
    Visits visitsOf(Expr const *e) const {
        auto const *binding = dyn_cast<BindingDecl>(cast<DeclRefExpr>(e->IgnoreParenImpCasts())->getDecl());
        auto const *loop = binding ? dyn_cast_or_null<CXXForRangeStmt>(loop_) : nullptr;
        if (!loop)
            return visits_;
        auto const all = cast<DecompositionDecl>(binding->getDecomposedDecl())->bindings();
        auto const index = static_cast<unsigned>(std::ranges::distance(all.begin(), std::ranges::find(all, binding)));
        return csa::visitsOf(loop->getRangeInit()->getType(), index);
    }

    // whether the code of the loop does not give `number`, which is another one in each iteration, another value. The
    // counter of a `for` is only taken for a number that is another one if that is proven for all of its changes.
    bool keepsNumber(ValueDecl const *number) const {
        return !loop_ || isa<ForStmt>(loop_) || !changes_->mayChange(Place{.variable = number}, loop_, loop_);
    }

    // `a[i]` and `a.at(i)`, if `a` is known to store its elements: an operator of another class can compute anything
    static std::optional<Subscript> subscript(Expr const *e) {
        if (auto const *access = dyn_cast<ArraySubscriptExpr>(e))
            return Subscript{access->getBase(), access->getIdx()};
        // not of a map, which can have the same element for different keys
        std::optional<Subscript> result;
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(e);
            op && op->getOperator() == OO_Subscript && op->getNumArgs() == 2)
            result = {op->getArg(0), op->getArg(1)};
        else if (auto const *call = dyn_cast<CallExpr>(e); call && call->getNumArgs() == 1)
            if (auto const *member = dyn_cast<MemberExpr>(call->getCallee()->IgnoreParenImpCasts());
                member && member->getMemberDecl()->getDeclName().getAsString() == "at")
                result = {member->getBase(), call->getArg(0)};
        if (!result)
            return std::nullopt;
        QualType const type = result->base->getType();
        auto const *record = type->getAsCXXRecordDecl();
        bool const isMap = record && isOneOf(record, {"map", "unordered_map"});
        bool const isStored = type->isDependentType() || (record && isOwner(record)) ||
                              (record && isOfLibrary(record) && !isMap && csa::visitsOf(type) == Visits::elements);
        return isStored ? result : std::nullopt;
    }

    // `p` in `*p`, or null
    static Expr const *pointerIn(Expr const *e) {
        if (auto const *unary = dyn_cast<UnaryOperator>(e); unary && unary->getOpcode() == UO_Deref)
            return unary->getSubExpr();
        auto const *op = dyn_cast<CXXOperatorCallExpr>(e);
        return op && op->getOperator() == OO_Star && op->getNumArgs() == 1 && isPointer(op->getArg(0)) ? op->getArg(0)
                                                                                                       : nullptr;
    }

    // whether it is a pointer that owns what it points to; in libstdc++, a base class of `shared_ptr` has the operators
    static bool isOwner(CXXRecordDecl const *record) {
        return isOneOf(record, {"unique_ptr", "shared_ptr", "__shared_ptr_access"});
    }

    // whether `*e` is something that is stored
    static bool isPointer(Expr const *e) {
        auto const *record = e->getType().getNonReferenceType()->getAsCXXRecordDecl();
        return csa::visitsOf(e->getType()) == Visits::elements ||
               (record && (isOwner(record) || isOneOf(record, {"optional"})));
    }

    // whether `e` is converted to a base class, which can have other elements than the object
    static bool isOnlyBase(Expr const *e) {
        auto const *made = e->getType().getNonReferenceType()->getAsCXXRecordDecl();
        auto const *from = withoutCopies(e)->getType().getNonReferenceType()->getAsCXXRecordDecl();
        return made && from && made->hasDefinition() && from->hasDefinition() && !isOfLibrary(from) &&
               from->isDerivedFrom(made);
    }

    // the operands of `a + b` or `a - b`, whether the operator is built in or not
    static std::optional<std::pair<Expr const *, Expr const *>> operands(Expr const *e, BinaryOperatorKind kind) {
        e = withoutCopies(e);
        if (auto const *bin = dyn_cast<BinaryOperator>(e); bin && bin->getOpcode() == kind)
            return std::pair{bin->getLHS(), bin->getRHS()};
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(e);
            op && op->getNumArgs() == 2 && op->getOperator() == BinaryOperator::getOverloadedOperator(kind))
            return std::pair{op->getArg(0), op->getArg(1)};
        return std::nullopt;
    }

    // `d` and `i` in `d + i` and `&d[i]`
    static std::optional<std::pair<Expr const *, Expr const *>> pointerSum(Expr const *e) {
        auto const *address = dyn_cast<UnaryOperator>(withoutCopies(e));
        if (!address || address->getOpcode() != UO_AddrOf)
            return operands(e, BO_Add);
        auto const element = subscript(withoutCopies(address->getSubExpr()));
        return element ? std::optional(std::pair{element->base, element->index}) : std::nullopt;
    }

    // whether both are written the same way, and so have the same value if nothing changes in between
    bool areSame(Expr const *a, Expr const *b) const {
        llvm::FoldingSetNodeID first;
        llvm::FoldingSetNodeID second;
        withoutCopies(a)->Profile(first, variable_->getASTContext(), true);
        withoutCopies(b)->Profile(second, variable_->getASTContext(), true);
        return first == second;
    }

    // whether something of this type that is made from an element is not larger than that
    static bool isView(QualType type) {
        if (type->isDependentType())
            return true;
        auto const *record = type.getNonReferenceType()->getAsCXXRecordDecl();
        if (!record || !isOfLibrary(record))
            return false;
        if (isOneOf(record, {"transform_view", "enumerate_view"}))
            return isView(cast<ClassTemplateSpecializationDecl>(record)->getTemplateArgs()[0].getAsType());
        Visits const visits = csa::visitsOf(type);
        return visits == Visits::elements || visits == Visits::numbers;
    }

    // whether the view of this name leaves out elements of a range or changes the order, or gives something of each
    static bool isAdaptor(StringRef name) {
        return std::ranges::contains(
            std::initializer_list<StringRef>{"all", "as_const", "common", "drop", "drop_while", "elements", "enumerate",
                                             "filter", "keys", "reverse", "take", "take_while", "transform", "values"},
            name);
    }
    // the same for what is on the right of a `|`
    static bool isAdaptor(Expr const *e) {
        e = withoutCopies(e);
        if (auto const call = standardCall(e))
            return isAdaptor(StringRef{call->name});
        auto const *ref = dyn_cast<DeclRefExpr>(e);
        bool isStandard = false;
        for (auto const *dc = ref ? ref->getDecl()->getDeclContext() : nullptr; dc; dc = dc->getParent())
            isStandard = isStandard || dc->isStdNamespace();
        return isStandard && ref->getDecl()->getIdentifier() && isAdaptor(ref->getDecl()->getName());
    }

    // the argument for `e`, if that is a parameter of the function that is called
    Expr const *argumentFor(Expr const *e) const {
        auto const *ref = caller_ ? dyn_cast<DeclRefExpr>(e->IgnoreParenImpCasts()) : nullptr;
        auto const *parameter = ref ? dyn_cast<ParmVarDecl>(ref->getDecl()) : nullptr;
        if (!parameter)
            return nullptr;
        // the object of `f(i)` is an argument, but not a parameter
        unsigned const index = parameter->getFunctionScopeIndex() + (isa<CXXOperatorCallExpr>(call_) ? 1 : 0);
        return index < call_->getNumArgs() ? call_->getArg(index) : nullptr;
    }

    // whether `index` is another number in each iteration
    bool isAnother(Expr const *index) const {
        index = withoutConversions(index, variable_->getASTContext());
        if (!index)
            return false;
        if (auto const *argument = argumentFor(index))
            return caller_->isAnother(argument);
        if (auto const *ref = dyn_cast<DeclRefExpr>(index); ref && isVariable(ref))
            return (visitsOf(index) == Visits::numbers || (visitsOf(index) == Visits::positions && !around_)) &&
                   keepsNumber(ref->getDecl());
        if (auto const sum = operands(index, BO_Add))
            return (isAnother(sum->first) && isOffset(sum->second)) || (isOffset(sum->first) && isAnother(sum->second));
        auto const difference = operands(index, BO_Sub);
        return difference && ((isAnother(difference->first) && isOffset(difference->second)) ||
                              (isOffset(difference->first) && isAnother(difference->second)));
    }

    // whether `e` is the same number in every iteration, also of the loops around: a constant or the name of something
    // that does not change, or a sum of those
    bool isOffset(Expr const *e) const {
        e = e->IgnoreParenCasts();
        if (!e->isValueDependent() && e->getIntegerConstantExpr(variable_->getASTContext()))
            return true;
        if (auto const *argument = argumentFor(e))
            return caller_->isOffset(argument);
        for (auto const kind : {BO_Add, BO_Sub})
            if (auto const both = operands(e, kind))
                return isOffset(both->first) && isOffset(both->second);
        auto const *ref = dyn_cast<DeclRefExpr>(e);
        if (ref && isa<NonTypeTemplateParmDecl>(ref->getDecl()))
            return true;
        if (!isa<DeclRefExpr, MemberExpr>(e) || (ref && ref->getDecl()->getType()->isReferenceType()))
            return false;
        auto const found = placeOf(e);
        return found && !found->isAnother &&
               std::ranges::none_of(found->place.steps, [](auto const &step) { return step == "[]" || step == "*"; }) &&
               isKept(found->place);
    }

    // `c` in an index `i + c`
    std::optional<std::int64_t> offset(Expr const *index) const {
        index = index->IgnoreParenCasts();
        if (auto const *argument = argumentFor(index))
            return caller_->offset(argument);
        if (isVariable(index))
            return 0;
        for (auto const kind : {BO_Add, BO_Sub})
            if (auto const both = operands(index, kind); both && !both->second->isValueDependent())
                if (auto const value = both->second->getIntegerConstantExpr(variable_->getASTContext()))
                    if (auto const other = offset(both->first))
                        return kind == BO_Add ? *other + value->getExtValue() : *other - value->getExtValue();
        return std::nullopt;
    }

    // whether `e` is the same thing in every iteration, also of the loops around
    bool isUnchanged(Expr const *e) const {
        auto const found = placeOf(e);
        return found && !found->isAnother && isKept(found->place);
    }

    // whether nothing in the loops, as far as their code shows, changes what is stored at `place`
    bool isKept(Place const &place) const {
        if (caller_)
            return caller_->isKept(place);
        auto const *function = owner(variable_);
        if (function && function->isDependentContext()) // most calls are not known yet; the result is incomplete
            return true;
        Stmt const *all = wholeFunction();
        return (!loop_ || !changes_->mayChange(place, loop_, all) ||
                (inner_ && place.isElement && !changes_->mayChange(place, loop_, all, inner_))) &&
               isKeptInContainer(place) && (!around_ || around_->isKept(place));
    }

    // the body of the function that the loop is in
    Stmt const *wholeFunction() const {
        auto const *function = owner(variable_);
        FunctionDecl const *def = nullptr;
        if (function)
            function->hasBody(def);
        return def ? def->getBody() : loop_;
    }

    // The container that the loop goes along, as it is written there, or null. `isMember`: whether the variable is only
    // a member of each element.
    struct Walked {
        Expr const *container = nullptr;
        bool isMember = false;
    };
    Walked walked(ValueDecl const *variable) const {
        Expr const *e = nullptr;
        std::optional<std::size_t> position; // of a structured binding
        if (auto const *range = dyn_cast_or_null<CXXForRangeStmt>(loop_)) {
            e = range->getRangeInit();
            if (auto const *binding = dyn_cast<BindingDecl>(variable)) {
                auto const all = cast<DecompositionDecl>(binding->getDecomposedDecl())->bindings();
                position = std::ranges::distance(all.begin(), std::ranges::find(all, binding));
            }
        } else if (auto const *loop = dyn_cast_or_null<ForStmt>(loop_)) {
            auto const *init = dyn_cast_or_null<Expr>(loop->getInit());
            auto const *local = dyn_cast<VarDecl>(variable);
            if (auto const assigned = init ? operands(init, BO_Assign) : std::nullopt)
                e = assigned->second;
            else if (local && !isa<ParmVarDecl>(local))
                e = initialValue(local);
        }
        Walked result;
        while (e) {
            e = withoutCopies(e);
            result.container = e;
            auto const *op = dyn_cast<CXXOperatorCallExpr>(e);
            auto const *construct = dyn_cast<CXXConstructExpr>(e);
            auto const call = standardCall(e);
            StringRef view;
            if (auto const *container = iteratedContainer(e))
                e = container;
            else if (auto const *cast = dyn_cast<ExplicitCastExpr>(e))
                e = cast->getSubExpr();
            else if (construct && construct->getNumArgs() > 0 &&
                     isOneOf(construct->getConstructor()->getParent(), {"span", "subrange"}))
                e = construct->getArg(0);
            else if (op && op->getOperator() == OO_Pipe && isAdaptor(op->getArg(1))) {
                auto const *ref = dyn_cast<DeclRefExpr>(withoutCopies(op->getArg(1)));
                view = ref ? ref->getDecl()->getName() : "";
                e = op->getArg(0);
            } else if (call && !call->arguments.empty() && isAdaptor(StringRef{call->name})) {
                view = call->name;
                e = call->arguments[0];
            } else if (call && call->name == "zip" && position && *position < call->arguments.size()) {
                e = call->arguments[*position];
                position.reset();
            } else
                break;
            if (view == "enumerate")
                position.reset();
            result.isMember = result.isMember || view == "elements" || view == "keys" || view == "values";
        }
        auto const *record = e ? e->getType().getNonReferenceType()->getAsCXXRecordDecl() : nullptr;
        // the elements of a map are looked up without their keys
        result.isMember = (result.isMember || position) && !(record && isOneOf(record, {"map", "unordered_map"}));
        return result;
    }

    // Whether the element that the loop is at also keeps what is at `place` if it is reached from the container:
    // `rows[i]` instead of `row`. Otherwise the same row could move along with the loop.
    bool isKeptInContainer(Place const &place) const {
        if (!loop_ || !place.variable || !isVariable(place.variable))
            return true;
        auto const [container, isMember] = walked(place.variable);
        if (!container)
            return true;
        auto const placeIn = [&](Walk const &walk) {
            auto found = walk.placeOf(container);
            if (!found)
                return std::optional<Place>{};
            if (auto const *member = walkedMember(container->getType().getNonReferenceType()->getAsCXXRecordDecl()))
                found->step(member->getNameAsString());
            found->step("[]");
            auto const inElement = place.steps | std::views::drop(place.isCursor ? 1 : 0);
            std::ranges::copy(inElement, std::back_inserter(found->place.steps));
            found->place.isContainer = place.isContainer && !isMember;
            return std::optional(std::move(found->place));
        };
        Walk alone{*this}; // for which a name from outside the loop is not another name for something
        alone.around_ = nullptr;
        auto const here = placeIn(alone);
        auto const outside = around_ ? placeIn(*around_) : std::nullopt;
        return (!here || isKeptInBody(*here)) && (!outside || areElementsKept(*outside));
    }

    // Whether nothing that is done in the loops, except in the loop `inside`, changes the elements at `place`.
    bool areElementsKept(Place const &place, Stmt const *inside = nullptr) const {
        return isKeptInBody(place, inside) && isKeptInContainer(place) &&
               (!around_ || around_->areElementsKept(place, loop_));
    }

    // the same for one iteration of this loop, without what gives the loop its elements
    bool isKeptInBody(Place const &place, Stmt const *inside = nullptr) const {
        auto const *all = wholeFunction();
        auto const isKeptIn = [&](Stmt const *s) { return !s || !changes_->mayChange(place, s, all, inside); };
        if (auto const *range = dyn_cast_or_null<CXXForRangeStmt>(loop_))
            return isKeptIn(range->getBody());
        if (auto const *loop = dyn_cast_or_null<ForStmt>(loop_))
            return isKeptIn(loop->getInc()) && isKeptIn(loop->getBody());
        return isKeptIn(loop_);
    }

    bool declares(ValueDecl const *variable) const { return loop_ && changes_->declares(loop_, variable); }

    // whether `variable` is the same one in all iterations of this loop and of those around it
    bool isOutside(ValueDecl const *variable) const {
        auto const *binding = dyn_cast<BindingDecl>(variable);
        auto const *declared = binding ? binding->getDecomposedDecl() : variable;
        auto const *function = owner(declared);
        auto const *inside = owner(variable_);
        return declared != variable_ && !declares(declared) && (!function || (inside && isWithin(inside, function))) &&
               (!around_ || around_->isOutside(variable));
    }

    // where `e` is stored, if that is known
    std::optional<Found> placeOf(Expr const *e, int depth = 0) const {
        e = withoutCopies(e);
        if (depth > 32)
            return std::nullopt;
        if (auto const *argument = argumentFor(e))
            return caller_->placeOf(argument, depth + 1);
        if (auto const *ref = dyn_cast<DeclRefExpr>(e))
            return placeOf(ref, depth);
        if (isa<CXXThisExpr>(e)) {
            if (!caller_)
                return Found{};
            if (auto const *op = dyn_cast<CXXOperatorCallExpr>(call_))
                return caller_->placeOf(op->getArg(0), depth + 1);
            auto const *member = dyn_cast<MemberExpr>(call_->getCallee()->IgnoreParenImpCasts());
            return member ? caller_->placeOfObject(member->getBase(), member->isArrow(), depth + 1) : std::nullopt;
        }
        if (auto const *member = dyn_cast<MemberExpr>(e)) {
            auto const *field = dyn_cast<FieldDecl>(member->getMemberDecl());
            if (!field || field->getParent()->isUnion())
                return std::nullopt;
            auto found = placeOfObject(member->getBase(), member->isArrow(), depth + 1);
            if (found)
                found->step(field->getNameAsString());
            return found;
        }
        if (auto const *member = dyn_cast<CXXDependentScopeMemberExpr>(e)) {
            auto found = member->isImplicitAccess() ? std::optional(Found{})
                                                    : placeOfObject(member->getBase(), member->isArrow(), depth + 1);
            if (found)
                found->step(member->getMember().getAsString());
            return found;
        }
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(e); op && op->getOperator() == OO_Arrow)
            return placeOfObject(op, true, depth + 1);
        if (auto const access = subscript(e))
            return placeOfElement(access->base, access->index, depth + 1);
        if (auto const *pointer = pointerIn(e)) {
            if (auto const sum = operands(pointer, BO_Add))
                return placeOfElement(sum->first, sum->second, depth + 1);
            return placeOfObject(pointer, true, depth + 1);
        }
        if (auto const *call = dyn_cast<CallExpr>(e))
            return placeOfCall(call, depth + 1);
        return std::nullopt;
    }

    std::optional<Found> placeOf(DeclRefExpr const *ref, int depth) const {
        auto const *variable = ref->getDecl();
        if (!isa<VarDecl, BindingDecl>(variable))
            return std::nullopt;
        if (isVariable(ref)) {
            // the loop around can come back to the same elements
            Visits const visits = visitsOf(ref);
            if (!isAnElement(visits) || (around_ && !isApart_))
                return std::nullopt;
            bool const isCursor = visits == Visits::places;
            return Found{.place = {.variable = variable, .isCursor = isCursor, .isElement = !isCursor},
                         .isAnother = !isCursor};
        }
        if (caller_) // one of the function that is called, or one that all of them share
            return owner(variable) ? std::nullopt : std::optional(Found{.place = {.variable = variable}});
        if (isOutside(variable))
            return Found{.place = {.variable = variable}};
        // another name for something
        auto const *local = dyn_cast<VarDecl>(variable);
        bool const isName =
            local && !local->isCXXForRangeDecl() && !isa<ParmVarDecl>(local) && declares(local) &&
            (local->getType()->isReferenceType() || local->getType().isConstQualified() ||
             (local->getType()->isPointerType() && !changes_->mayChange(Place{.variable = local}, loop_, loop_)));
        auto const *value = isName ? initialValue(local) : nullptr;
        return value ? placeOf(value, depth + 1) : std::nullopt;
    }

    // the place of `object`, or of what it points to
    std::optional<Found> placeOfObject(Expr const *object, bool isArrow, int depth) const {
        object = withoutCopies(object);
        bool const isThis = isa<CXXThisExpr>(object);
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(object); op && op->getOperator() == OO_Arrow) {
            if (!isPointer(op->getArg(0)))
                return std::nullopt;
            object = op->getArg(0);
        }
        auto found = placeOf(object, depth);
        if (found && isArrow && !isThis)
            found->step("*");
        return found;
    }

    std::optional<Found> placeOfElement(Expr const *base, Expr const *index, int depth) const {
        bool const isNext = isAnother(index);
        if (!isNext && !isOffset(index))
            return std::nullopt;
        // No two iterations have the same index. If the loop around comes back to them, it has to have other elements.
        bool const isAgain = isNext && around_ && !isApart_;
        auto found = isAgain ? around_->placeOf(base, depth) : placeOf(base, depth);
        if (!found || (isAgain && !found->isAnother))
            return std::nullopt;
        found->isAnother = found->isAnother || isNext;
        found->step("[]");
        return found;
    }

    // the function that `call` calls, as a part of this loop
    Walk inside(CallExpr const *call) const {
        Walk result = *this;
        result.caller_ = this;
        result.call_ = call;
        if (around_)
            result.around_ = std::make_shared<Walk const>(around_->inside(call));
        ++result.depth_;
        return result;
    }

    std::optional<Found> placeOfCall(CallExpr const *call, int depth) const {
        if (auto const *same = movedFrom(call))
            return placeOf(same, depth);
        auto const *callee = call->getDirectCallee();
        if (!callee || depth_ > 3)
            return std::nullopt;
        auto const *method = dyn_cast<CXXMethodDecl>(callee);
        auto const *member = dyn_cast<MemberExpr>(call->getCallee()->IgnoreParenImpCasts());
        if (method && member && isOfLibrary(method->getParent())) {
            StringRef const name = method->getIdentifier() ? method->getName() : "";
            if (!std::ranges::contains(std::initializer_list<StringRef>{"begin", "data", "get", "value"}, name))
                return std::nullopt;
            auto found = placeOfObject(member->getBase(), member->isArrow(), depth);
            if (found && name == "value")
                found->step("*");
            return found;
        }
        if (auto const *result = returned(callee))
            return inside(call).placeOf(result, depth);
        // what a constant object gives without arguments is taken for the same thing each time
        FunctionDecl const *def = nullptr;
        if (!method || !method->isConst() || !member || call->getNumArgs() > 0 || callee->hasBody(def))
            return std::nullopt;
        auto const found = placeOfObject(member->getBase(), member->isArrow(), depth);
        return found && !found->isAnother ? found : std::nullopt;
    }

    Part partOfCall(CallExpr const *call) const {
        if (auto const *same = movedFrom(call))
            return partOf(same);
        if (auto const standard = standardCall(call); standard && !standard->arguments.empty()) {
            auto const &given = standard->arguments;
            if (standard->name == "iota" && given.size() == 2)
                return partBetween(given[0], given[1]);
            if (standard->name == "zip") { // it ends with the first of them that does
                auto const parts = given | std::views::transform([&](Expr const *range) { return partOf(range); });
                auto const [least, most] = std::ranges::minmax(parts);
                return least == Part::none ? std::min(most, Part::size) : least;
            }
            QualType const type = given[0]->getType().getNonReferenceType();
            auto const *record = type->getAsCXXRecordDecl();
            bool const isKnownSize = type->isDependentType() || type->isArrayType() || (record && isOfLibrary(record));
            bool const isNotLarger = isAdaptor(standard->name)
                                         ? isView(call->getType())
                                         : (standard->name == "min" && given.size() == 2 && type->isIntegerType()) ||
                                               ((standard->name == "size" || standard->name == "ssize") && isKnownSize);
            return isNotLarger ? partOf(given[0]) : Part::none;
        }
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(call); op && op->getOperator() == OO_Pipe)
            return isView(call->getType()) && isAdaptor(op->getArg(1)) ? partOf(op->getArg(0)) : Part::none;
        auto const *member = dyn_cast<MemberExpr>(call->getCallee()->IgnoreParenImpCasts());
        auto const *method = member ? dyn_cast<CXXMethodDecl>(member->getMemberDecl()) : nullptr;
        if (method && method->getIdentifier() && isOfLibrary(method->getParent())) {
            if (method->getName() == "size" && call->getNumArgs() == 0)
                return partOf(member->getBase());
            if (method->getName() == "subspan" || method->getName() == "substr")
                return call->getNumArgs() == 2 ? std::min(partOf(call->getArg(1)), Part::size)
                                               : Part::none; // its length
            return Part::none;
        }
        if (!method && !call->getDirectCallee()) // in a template that is not instantiated
            if (auto const *container = subjectOf(call, {"size"}))
                return partOf(container);
        auto const *callee = call->getDirectCallee();
        auto const *result = callee && depth_ <= 3 ? returned(callee) : nullptr;
        return result ? inside(call).partOf(result) : Part::none;
    }
};

} // namespace csa
