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

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

export module csa.partitions;

import csa.symbols;
import csa.changes;
import csa.ranges;
import csa.counters;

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
    unknown,  // anything, also what it was before
    numbers,  // another number
    elements, // another element of a container
    places,   // a pointer or iterator to another element
};

namespace {

bool isOneOf(CXXRecordDecl const *record, std::initializer_list<StringRef> names) {
    return isOfLibrary(record) && record->getIdentifier() && std::ranges::contains(names, record->getName());
}

} // namespace

// What a loop over a range of this type gets, or one with an iterator of this type. Views and iterators that are not
// listed can compute what they give, or give the same element more than once, such as `std::views::repeat`.
export Visits visitsOf(QualType type, int depth = 0) {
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
    // these leave out elements or change the order, or select a member of each
    auto const *special = dyn_cast<ClassTemplateSpecializationDecl>(record);
    if (special && isOneOf(record, {"ref_view", "owning_view", "filter_view", "take_view", "take_while_view",
                                    "drop_view", "drop_while_view", "reverse_view", "common_view", "as_const_view",
                                    "elements_view", "subrange", "reverse_iterator"}))
        return visitsOf(special->getTemplateArgs()[0].getAsType(), depth + 1);
    if (isOfLibrary(record)) { // the iterator of a view
        auto const *around = dyn_cast<CXXRecordDecl>(record->getDeclContext());
        return around ? visitsOf(around->getASTContext().getCanonicalTagType(around), depth + 1) : Visits::unknown;
    }
    // another class gives what its iterators do
    auto const begin = record->lookup(&record->getASTContext().Idents.get("begin"));
    std::optional<Visits> result;
    auto const add = [&](Visits visits) { result = result.value_or(visits) == visits ? visits : Visits::unknown; };
    for (auto const *decl : begin) {
        auto const *method = dyn_cast<CXXMethodDecl>(decl);
        add(method && !method->getReturnType()->isUndeducedType() ? visitsOf(method->getReturnType(), depth + 1)
                                                                  : Visits::unknown);
    }
    if (begin.empty())
        for (auto const &base : record->bases())
            if (isContainer(base.getType()))
                add(visitsOf(base.getType(), depth + 1));
    return result.value_or(Visits::unknown);
}

// A loop, or a function that is called with the variable of one, for the question what belongs to an iteration.
export class Walk {
  public:
    // `changed`: what the loop changes, or null if nothing can change
    // `around`: if this loop starts again at the same numbers for each part of an enclosing loop, that loop
    Walk(ValueDecl const *variable, Visits visits, std::shared_ptr<Changed const> changed,
         std::shared_ptr<Walk const> around, Symbols const &symbols)
        : variable_(variable), visits_(visits), changed_(std::move(changed)), around_(std::move(around)),
          symbols_(symbols) {}

    // Whether `e` is stored in, or is, another element of a container in each iteration. Then all of them together are
    // at most what is in that container, by the definition of `total`.
    bool isElement(Expr const *e, int depth = 0) const {
        if (!keepsSizes(e))
            return false;
        e = withoutCopies(e);
        if (isVariable(e))
            return visits_ == Visits::elements;
        if (depth > 16 || !references(e, variable_))
            return false;
        // what an iterator calls with `->` is printed like the iterator itself, which moves
        auto const *op = dyn_cast<CXXOperatorCallExpr>(e);
        if (changed_ && !(op && op->getOperator() == OO_Arrow) && changed_->writes(e, true))
            return false;
        if (auto const *cast = dyn_cast<ExplicitCastExpr>(e))
            return isView(cast->getType()) && isElement(cast->getSubExpr(), depth + 1);
        if (auto const access = subscript(e)) // no two iterations have the same index, or the element has an element
            return (isAnother(access->index) && isFixed(access->base) && isApart(access->base)) ||
                   (isElement(access->base, depth + 1) && isFixed(access->index));
        if (auto const *pointer = pointerIn(e))
            return isAtElement(pointer, depth + 1);
        if (auto const *member = dyn_cast<MemberExpr>(e))
            return isa<FieldDecl>(member->getMemberDecl()) && // and not a static one
                   isObjectElement(member->getBase(), member->isArrow(), depth + 1);
        if (auto const *member = dyn_cast<CXXDependentScopeMemberExpr>(e))
            return !member->isImplicitAccess() && isObjectElement(member->getBase(), member->isArrow(), depth + 1);
        if (auto const *construct = dyn_cast<CXXConstructExpr>(e))
            return construct->getNumArgs() == 2 &&
                   isOneOf(construct->getConstructor()->getParent(),
                           {"span", "basic_string_view", "subrange", "iota_view"}) &&
                   isPartBetween(construct->getArg(0), construct->getArg(1), depth + 1);
        if (auto const *call = dyn_cast<CallExpr>(e))
            return isElementOfCall(call, depth + 1);
        return false;
    }

    // whether the pointer or iterator `p` is at another element in each iteration
    bool isAtElement(Expr const *p, int depth = 0) const {
        p = withoutCopies(p);
        if (isVariable(p))
            return visits_ == Visits::places || isElement(p, depth); // or what an element points to
        if (auto const sum = operands(p, BO_Add)) {
            auto const [lhs, rhs] = *sum;
            return (isAnother(rhs) && isFixed(lhs) && isApart(lhs) && visitsOf(lhs->getType()) == Visits::elements) ||
                   (isVariable(withoutCopies(lhs)) && visits_ == Visits::places && isFixed(rhs));
        }
        return isElement(p, depth);
    }

    // Whether what is between `first` and `last`, or starts at `first` and has the length `last`, is a part.
    bool isPartBetween(Expr const *first, Expr const *last, int depth = 0) const {
        if (!last->getType()->isDependentType() && !last->getType().getNonReferenceType()->isIntegerType()) {
            auto const end = operands(last, BO_Add);
            auto const start = operands(first, BO_Add);
            return end && isElement(end->second, depth) &&
                   symbols_.print(start ? start->first : first) == symbols_.print(end->first);
        }
        // a number that a range of numbers starts with can be negative, if it is not stored like the end
        auto const isStart = [&] {
            if (!first->getType()->isIntegerType() || isElement(first, depth))
                return true;
            auto const value =
                first->isValueDependent() ? std::nullopt : first->getIntegerConstantExpr(variable_->getASTContext());
            return value && !value->isNegative();
        };
        return isStoredLength(last, depth) && isStart();
    }

    // Whether `e` is an element of a container, or a member of one, whichever it is. Then its name stands for the
    // largest of them. Anything else that depends on the variable is computed from it.
    bool isStored(Expr const *e) const {
        e = withoutCopies(e);
        if (isVariable(e))
            return visits_ == Visits::elements || visits_ == Visits::places;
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

    // Whether `from` is where the previous part ends if `to` is the end of this one: `row[i]` and `row[i + 1]`. Then a
    // loop from one to the other has other numbers for each of them.
    bool areEnds(Expr const *from, Expr const *to) const {
        auto const first = subscript(withoutCopies(from));
        auto const last = subscript(withoutCopies(to));
        if (!first || !last || !isElement(from) || !isElement(to) ||
            symbols_.print(first->base) != symbols_.print(last->base))
            return false;
        auto const start = offset(first->index);
        auto const end = offset(last->index);
        return start && end && *end == *start + 1;
    }

  private:
    ValueDecl const *variable_;
    Visits visits_;
    std::shared_ptr<Changed const> changed_;
    std::shared_ptr<Walk const> around_;
    Symbols const &symbols_;

    struct Subscript {
        Expr const *base;
        Expr const *index;
    };

    bool isVariable(Expr const *e) const {
        auto const *ref = dyn_cast<DeclRefExpr>(e->IgnoreParenImpCasts());
        auto const *binding = ref ? dyn_cast<BindingDecl>(ref->getDecl()) : nullptr;
        return ref && (ref->getDecl() == variable_ || (binding && binding->getDecomposedDecl() == variable_));
    }

    // `a[i]` and `a.at(i)`, if `a` is known to store its elements: an operator of another class can compute anything
    static std::optional<Subscript> subscript(Expr const *e) {
        if (auto const *access = dyn_cast<ArraySubscriptExpr>(e))
            return Subscript{access->getBase(), access->getIdx()};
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
        bool const isStored = type->isDependentType() || (record && isOneOf(record, {"unique_ptr", "shared_ptr"})) ||
                              (record && isOfLibrary(record) && visitsOf(type) == Visits::elements);
        return isStored ? result : std::nullopt;
    }

    // `p` in `*p` and in what `p->` calls, or null
    static Expr const *pointerIn(Expr const *e) {
        if (auto const *unary = dyn_cast<UnaryOperator>(e); unary && unary->getOpcode() == UO_Deref)
            return unary->getSubExpr();
        auto const *op = dyn_cast<CXXOperatorCallExpr>(e);
        return op && op->getNumArgs() == 1 && (op->getOperator() == OO_Star || op->getOperator() == OO_Arrow)
                   ? op->getArg(0)
                   : nullptr;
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

    // whether something of this type that is made from an element is not larger than that
    static bool isView(QualType type) {
        auto const *record = type.getNonReferenceType()->getAsCXXRecordDecl();
        return !record ||
               (isOfLibrary(record) && (visitsOf(type) == Visits::elements || isOneOf(record, {"transform_view"})));
    }

    bool isObjectElement(Expr const *object, bool isArrow, int depth) const {
        return isArrow ? isAtElement(object, depth) : isElement(object, depth);
    }

    // whether `index` is another number in each iteration
    bool isAnother(Expr const *index) const {
        if (visits_ != Visits::numbers)
            return false;
        index = index->IgnoreParens();
        while (auto const *cast = dyn_cast<CastExpr>(index)) {
            // in a type that is too short, different numbers become the same
            QualType const type = cast->getType();
            if (!type->isDependentType() &&
                (!type->isIntegerType() || variable_->getASTContext().getIntWidth(type) < 32))
                return false;
            index = cast->getSubExpr()->IgnoreParens();
        }
        if (isVariable(index))
            return true;
        if (auto const sum = operands(index, BO_Add))
            return (isAnother(sum->first) && isFixed(sum->second)) || (isFixed(sum->first) && isAnother(sum->second));
        auto const difference = operands(index, BO_Sub);
        return difference && ((isAnother(difference->first) && isFixed(difference->second)) ||
                              (isFixed(difference->first) && isAnother(difference->second)));
    }

    // `c` in an index `i + c`
    std::optional<std::int64_t> offset(Expr const *index) const {
        index = index->IgnoreParenCasts();
        if (isVariable(index))
            return 0;
        for (auto const kind : {BO_Add, BO_Sub})
            if (auto const both = operands(index, kind); both && isVariable(both->first->IgnoreParenCasts()))
                if (Expr const *added = both->second; !added->isValueDependent())
                    if (auto const value = added->getIntegerConstantExpr(variable_->getASTContext()))
                        return kind == BO_Add ? value->getExtValue() : -value->getExtValue();
        return std::nullopt;
    }

    // whether `e` is the same thing in every iteration
    bool isFixed(Stmt const *e) const {
        if (!e)
            return true;
        if (auto const *ref = dyn_cast<DeclRefExpr>(e)) {
            if (references(ref, variable_))
                return false;
            if (!changed_ || !changed_->contains(ref, false))
                return true;
            // another name for something that is
            auto const *local = dyn_cast<VarDecl>(ref->getDecl());
            return local && (local->getType()->isReferenceType() || local->getType().isConstQualified()) &&
                   !changed_->writes(ref, false) && initialValue(local) && isFixed(initialValue(local));
        }
        if (changed_ && changed_->writes(e, false))
            return false;
        if (auto const *unary = dyn_cast<UnaryOperator>(e); unary && unary->isIncrementDecrementOp())
            return false;
        if (auto const *binary = dyn_cast<BinaryOperator>(e); binary && binary->isAssignmentOp())
            return false;
        if (auto const *call = dyn_cast<CallExpr>(e); call && !givesTheSame(call))
            return false;
        return std::ranges::all_of(e->children(), [&](Stmt const *child) { return isFixed(child); });
    }

    // whether `call` gives the same thing each time, if it gets the same
    static bool givesTheSame(CallExpr const *call) {
        auto const *callee = call->getDirectCallee();
        if (!callee)
            return call->isTypeDependent() || call->getCallee()->isTypeDependent();
        auto const *method = dyn_cast<CXXMethodDecl>(callee);
        if (method ? method->isConst() || isOfLibrary(method->getParent()) : callee->isInStdNamespace())
            return true;
        auto const *result = returned(callee);
        return result && isSelection(result);
    }

    // `x` if `return x;` is all that `callee` does, and nothing else can be called instead
    static Expr const *returned(FunctionDecl const *callee) {
        auto const *method = dyn_cast<CXXMethodDecl>(callee);
        FunctionDecl const *def = nullptr;
        if ((method && method->isVirtual()) || callee->isWeak() || !callee->hasBody(def) || def->isDependentContext())
            return nullptr;
        auto const *body = dyn_cast<CompoundStmt>(def->getBody());
        auto const *only = body && body->size() == 1 ? dyn_cast<ReturnStmt>(body->body_front()) : nullptr;
        return only ? only->getRetValue() : nullptr;
    }

    // whether a member function gives something that its object has, and not something that all objects share
    static bool selectsFromObject(FunctionDecl const *fd) {
        auto const *method = dyn_cast_or_null<CXXMethodDecl>(fd);
        if (!method || method->isStatic())
            return false;
        auto const *result = returned(method);
        return isOfLibrary(method->getParent()) || (result && isSelection(result) && !rootVariable(result));
    }

    // whether an element of `container` is not visited again for the next part of the loop around this one
    bool isApart(Expr const *container) const { return !around_ || around_->isElement(container); }

    // Whether `length` is a stored number, or the difference between two of them.
    bool isStoredLength(Expr const *length, int depth) const {
        if (auto const difference = operands(length, BO_Sub))
            return isElement(difference->first, depth) && isElement(difference->second, depth);
        return isElement(length, depth);
    }

    bool isElementOfCall(CallExpr const *call, int depth) const {
        std::vector<Expr const *> arguments;
        std::ranges::copy_if(call->arguments(), std::back_inserter(arguments),
                             [](Expr const *argument) { return !isa<CXXDefaultArgExpr>(argument); });
        auto const areFixed = [&](Expr const *except) {
            return std::ranges::all_of(arguments, [&](auto const *arg) { return arg == except || isFixed(arg); });
        };
        // a member function of an element
        Expr const *callee = call->getCallee()->IgnoreParenImpCasts();
        if (auto const *member = dyn_cast<MemberExpr>(callee);
            member && isObjectElement(member->getBase(), member->isArrow(), depth) && areFixed(nullptr))
            return selectsFromObject(call->getDirectCallee());
        if (auto const *member = dyn_cast<CXXDependentScopeMemberExpr>(callee);
            member && !member->isImplicitAccess() && isObjectElement(member->getBase(), member->isArrow(), depth) &&
            areFixed(nullptr))
            return true;
        // a view of an element, or something else that is not larger
        bool const givesView = call->getType()->isRecordType() && isView(call->getType());
        auto const standard = standardCall(call);
        if (standard && !standard->arguments.empty()) {
            auto const &given = standard->arguments;
            if (standard->name == "iota" && given.size() == 2)
                return isPartBetween(given[0], given[1], depth);
            if (givesView || std::ranges::contains(std::initializer_list<StringRef>{"size", "ssize", "get", "as_const",
                                                                                    "move", "forward", "min"},
                                                   StringRef{standard->name}))
                return isElement(given[0], depth) && areFixed(given[0]);
        }
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(call); op && op->getOperator() == OO_Pipe && givesView)
            return isElement(op->getArg(0), depth) && isFixed(op->getArg(1));
        if (auto const *member = dyn_cast<MemberExpr>(callee);
            member && givesView && arguments.size() == 2 &&
            std::ranges::contains(std::initializer_list<StringRef>{"subspan", "substr"},
                                  StringRef{member->getMemberDecl()->getDeclName().getAsString()}))
            return isFixed(member->getBase()) && isPartBetween(arguments[0], arguments[1], depth);
        return !around_ && isElementOfFunction(call, arguments, depth);
    }

    // a function that selects an element: what is an element for its parameter, is one here
    bool isElementOfFunction(CallExpr const *call, std::vector<Expr const *> const &arguments, int depth) const {
        auto const *fd = call->getDirectCallee();
        auto const *result = fd ? returned(fd) : nullptr;
        if (!result)
            return false;
        FunctionDecl const *def = nullptr;
        fd->hasBody(def);
        // the object of `f(i)` is an argument, but not a parameter
        std::size_t const first =
            isa<CXXOperatorCallExpr>(call) && isa<CXXMethodDecl>(fd) && !cast<CXXMethodDecl>(fd)->isStatic() ? 1 : 0;
        if (auto const *member = dyn_cast<CXXMemberCallExpr>(call); member && !isFixed(member->getCallee()))
            return false;
        std::optional<Walk> inside;
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            if (isFixed(arguments[i]))
                continue;
            Visits const visits = isAnother(arguments[i])          ? Visits::numbers
                                  : isElement(arguments[i], depth) ? Visits::elements
                                                                   : Visits::unknown;
            if (inside || i < first || i - first >= def->getNumParams() || visits == Visits::unknown)
                return false;
            inside.emplace(def->getParamDecl(static_cast<unsigned>(i - first)), visits, nullptr, nullptr, symbols_);
        }
        return inside && (inside->isElement(result, depth) ||
                          (result->getType()->isIntegerType() && inside->isStoredLength(result, depth)));
    }
};

} // namespace csa
