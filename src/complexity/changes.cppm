// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Whether a size that depends on a variable can still be taken for what it was at the start of the function. That is
// only so if every use of the variable is one that is known to leave the size alone: anything that is not recognized
// here counts as a change. This does not look at the order of the statements, nor at other names for the same object.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/OperationKinds.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"
#include "clang/AST/Type.h"
#include "clang/Basic/CharInfo.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

export module csa.changes;

import csa.polynomial;
import csa.symbols;

using namespace clang;

namespace csa {

// whether an object of this type has a size of its own; a reference is another name for something that has
export bool isContainer(QualType type) {
    auto const *record = type->getAsCXXRecordDecl();
    if (auto const *special = type->getAs<TemplateSpecializationType>(); special && !record) // `Matrix<T>`
        if (auto const *made = dyn_cast_or_null<ClassTemplateDecl>(special->getTemplateName().getAsTemplateDecl()))
            record = made->getTemplatedDecl();
    if (!record || !record->hasDefinition())
        return false;
    DeclarationName const begin = &record->getASTContext().Idents.get("begin");
    auto hasBegin = [&](CXXRecordDecl const *r) { return !r->lookup(begin).empty(); };
    return hasBegin(record) || !record->forallBases([&](CXXRecordDecl const *base) { return !hasBegin(base); });
}

// `x` in `std::move(x)`, `std::forward<T>(x)` and `std::as_const(x)`, which are `x` itself, or null
export Expr const *movedFrom(Expr const *e) {
    auto const *call = dyn_cast<CallExpr>(e);
    auto const *callee = call ? call->getDirectCallee() : nullptr;
    if (!callee || call->getNumArgs() != 1 || !callee->isInStdNamespace() || !callee->getIdentifier())
        return nullptr;
    StringRef const name = callee->getName();
    return name == "move" || name == "forward" || name == "as_const" ? call->getArg(0) : nullptr;
}

// Where a number, or a container with a size, is stored: from a variable, or the current object if that is null,
// through members, elements ("[]", whichever one it is) and pointers ("*").
export struct Place {
    ValueDecl const *variable = nullptr;
    std::vector<std::string> steps = {};
    bool isContainer = false; // what matters is how many elements it has, and not what they are
    bool isCursor = false;    // the variable is a pointer or iterator that goes along the elements
};

namespace {

bool isOneOf(NamedDecl const *decl, std::initializer_list<std::string_view> names) {
    return decl->getIdentifier() && std::ranges::contains(names, std::string_view{decl->getName()});
}

// Whether nothing can be written through a constant of this type: it has no pointers or references to something that is
// not constant, and nothing mutable.
bool isConstantAllTheWay(QualType type, int depth = 0) {
    type = type.getCanonicalType();
    if (type->isDependentType() || depth > 8)
        return false;
    if (type->isPointerType() || type->isReferenceType()) {
        QualType const pointee = type->getPointeeType();
        return pointee->isFunctionType() || (pointee.isConstQualified() && isConstantAllTheWay(pointee, depth + 1));
    }
    if (auto const *array = type->getAsArrayTypeUnsafe())
        return isConstantAllTheWay(array->getElementType(), depth + 1);
    auto const *record = type->getAsCXXRecordDecl();
    if (!record)
        return type->isArithmeticType() || type->isEnumeralType();
    if (!record->hasDefinition())
        return false;
    if (record->isInStdNamespace()) {
        auto const *container = dyn_cast<ClassTemplateSpecializationDecl>(record);
        if (container && isOneOf(container, {"span", "shared_ptr", "unique_ptr"})) { // like a pointer
            QualType const pointee = container->getTemplateArgs().get(0).getAsType();
            return pointee.isConstQualified() && isConstantAllTheWay(pointee, depth + 1);
        }
        return container && // these own their elements
               isOneOf(container, {"vector", "array", "deque", "list", "forward_list", "basic_string",
                                   "basic_string_view", "map", "multimap", "set", "multiset", "unordered_map",
                                   "unordered_multimap", "unordered_set", "unordered_multiset", "pair", "optional"}) &&
               std::ranges::all_of(container->getTemplateArgs().asArray(), [&](TemplateArgument const &argument) {
                   if (argument.getKind() != TemplateArgument::Type)
                       return true;
                   auto const *policy = argument.getAsType()->getAsCXXRecordDecl();
                   return (policy && policy->isInStdNamespace() &&
                           isOneOf(policy, {"allocator", "less", "greater", "hash", "equal_to", "char_traits"})) ||
                          isConstantAllTheWay(argument.getAsType(), depth + 1);
               });
    }
    return std::ranges::all_of(record->bases(),
                               [&](auto const &base) { return isConstantAllTheWay(base.getType(), depth + 1); }) &&
           std::ranges::all_of(record->fields(), [&](FieldDecl const *field) {
               return !field->isMutable() && isConstantAllTheWay(field->getType(), depth + 1);
           });
}

// The types of which `s` casts a `const` away, as in `const_cast<int &>(r)`: a constant of such a type may be written.
void findCastAway(Stmt const *s, std::vector<QualType> &types) {
    if (!s)
        return;
    if (auto const *cast = dyn_cast<ExplicitCastExpr>(s)) {
        Expr const *from = cast->getSubExpr()->IgnoreParenImpCasts();
        QualType to = cast->getType();
        QualType old = from->getType();
        if (!cast->isGLValue()) {
            to = to->getPointeeType();
            old = old->isArrayType() ? old->getAsArrayTypeUnsafe()->getElementType() : old->getPointeeType();
        }
        bool const isUnknown = isa<CXXConstCastExpr>(cast) &&
                               (to.isNull() || old.isNull() || to->isDependentType() || old->isDependentType());
        if (isUnknown || (!to.isNull() && !old.isNull() && old.isConstQualified() && !to.isConstQualified()))
            types.push_back(isUnknown || old->isVoidType() ? QualType{} : old.getCanonicalType().getUnqualifiedType());
    }
    for (auto const *child : s->children())
        findCastAway(child, types);
}

class Uses {
  public:
    // `function` is the body of the function that the variable is used in. Without a variable, the size is a number in
    // the current object: `size_` or `limits_.low`.
    Uses(Symbol const &size, ValueDecl const *variable, Stmt const *function)
        : variable_(variable), type_(variable ? typeOf(variable) : QualType{}), function_(function) {
        std::string const text = (variable ? "" : ".") + size.name().text;
        std::string_view name = text;
        bool const isDirect = name.find_first_of("*&[(") == std::string_view::npos && !name.contains("->");
        name.remove_prefix(std::min(name.find_first_not_of("*&"), name.size()));
        std::string const spelled = variable ? variable->getNameAsString() : "";
        isVariable_ = isDirect && name == spelled;
        SizeKind const kind = size.withoutLogarithm().kind();
        if (kind == SizeKind::plain)
            subject_ = isDirect ? Subject::number : Subject::content;
        else if (type_->isRecordType() && !isIterator() &&
                 (kind != SizeKind::count || name.find_first_of("[(") != std::string_view::npos))
            subject_ = Subject::content; // the sizes of the elements of a copy
        else
            subject_ = Subject::container;
        if (name.starts_with(spelled))
            for (name.remove_prefix(spelled.size()); name.starts_with('.');) {
                name.remove_prefix(1);
                auto const end = std::ranges::find_if_not(name, isAsciiIdentifier);
                std::string field{name.begin(), end};
                name.remove_prefix(field.size());
                if (name.starts_with('('))
                    break; // a member function
                members_.push_back(std::move(field));
            }
    }

    // `place` must exist as long as this does
    Uses(Place const &place, Stmt const *function)
        : variable_(place.variable), type_(variable_ ? typeOf(variable_) : QualType{}), function_(function),
          subject_(Subject::content), isVariable_(false), place_(&place) {
        if (place.steps.empty() && variable_ && !place.isCursor && type_.getNonReferenceType()->isScalarType())
            subject_ = Subject::number; // of a pointer, only where it is matters
        std::ranges::copy(place.steps | std::views::take_while([](auto const &step) { return isMember(step); }),
                          std::back_inserter(members_));
    }

    // whether all uses of the variable in `s` leave the size alone
    bool areReads(Stmt const *s) {
        if (!s)
            return true;
        if (isa<UnaryExprOrTypeTraitExpr, CXXNoexceptExpr>(s)) // not evaluated
            return true;
        // A container is known by the same name for the caller whatever happens to it, unless it is a copy.
        if (subject_ == Subject::container && type_->isReferenceType() && !type_->getPointeeType()->isPointerType())
            return true;
        if (auto const *lambda = dyn_cast<LambdaExpr>(s)) // capturing a variable is not a use of it
            return areReads(lambda->getBody()) &&
                   std::ranges::all_of(lambda->captures(), [&](LambdaCapture const &capture) {
                       auto const *init =
                           capture.capturesVariable() ? dyn_cast<VarDecl>(capture.getCapturedVar()) : nullptr;
                       return !init || !init->isInitCapture() || areReads(init->getInit());
                   });
        if (auto const *ref = dyn_cast<DeclRefExpr>(s); ref && ref->getDecl() == variable_)
            return isRead(ref);
        if (auto const *object = dyn_cast<CXXThisExpr>(s); object && !variable_)
            return isRead(object);
        parents_.push_back(s);
        bool result = false;
        if (auto const *loop = dyn_cast<CXXForRangeStmt>(s)) // as it is written
            result = areReads(loop->getInit()) && areReads(loop->getRangeInit()) && areReads(loop->getBody());
        else
            result = std::ranges::all_of(s->children(), [&](Stmt const *child) { return areReads(child); });
        parents_.pop_back();
        return result;
    }

  private:
    enum class Subject {
        number,    // the value of the variable, or of a member of it
        content,   // something else that can be found from it: behind a pointer, or an element
        container, // the number of elements of a container
    };
    ValueDecl const *variable_;
    QualType type_;
    Stmt const *function_;
    mutable std::optional<std::vector<QualType>> castAway_; // see findCastAway; null for any type
    Subject subject_;
    bool isVariable_;                   // the size is that of the variable itself
    std::vector<std::string> members_;  // or else that of this member
    std::vector<Stmt const *> parents_; // of the statement that is looked at, the nearest last
    Place const *place_ = nullptr;      // if it is known what the size is of

    // a structured binding of a reference is a reference too, although its type does not say so
    static QualType typeOf(ValueDecl const *variable) {
        QualType const type = variable->getType();
        auto const *binding = dyn_cast<BindingDecl>(variable);
        bool const isReference = binding && binding->getDecomposedDecl()->getType()->isReferenceType();
        return isReference && !type->isReferenceType() ? variable->getASTContext().getLValueReferenceType(type) : type;
    }

    static bool isAsciiIdentifier(char c) { return isAsciiIdentifierContinue(c); }

    // the part of the variable that is looked at, while following an expression from the variable outwards
    struct Part {
        std::vector<std::string> members = {};
        bool isKnown = true;                 // whether `members` is all there is to know
        bool isBehind = false;               // behind a pointer
        bool isElement = false;              // of a standard container
        bool isPointer = false;              // `this`: a pointer to all of it
        std::vector<std::string> steps = {}; // see Place
        bool isInUnion = false;
    };

    static bool isMember(std::string_view step) { return step != "[]" && step != "*"; }

    // Whether nothing that is done with `part` changes what is stored at the place: it is an element of the container,
    // or it is in another member of the same object. A pointer in that member can lead back to the place. `type`: that
    // of the part.
    bool isBesidePlace(Part const &part, QualType type) const {
        if (!place_ || part.isInUnion)
            return false;
        auto const [mine, other] = std::ranges::mismatch(place_->steps, part.steps);
        if (other == part.steps.end())
            return false;
        if (mine == place_->steps.end())
            return place_->isContainer && *other == "[]";
        bool const isPointer = type->isPointerType() && type->getPointeeType()->isRecordType();
        return isMember(*mine) && isMember(*other) && !isPointer &&
               std::ranges::find(other, part.steps.end(), "*") == part.steps.end();
    }

    // whether a member function of a standard class only reads a size, or cannot add elements to the container
    bool isHarmlessCall(CXXMethodDecl const *method, Part const &part) const {
        if (!place_ || !method || !method->getParent()->isInStdNamespace())
            return false;
        return isOneOf(method, {"size", "length", "empty"}) ||
               (place_->isContainer && part.steps == place_->steps &&
                isOneOf(method,
                        {"begin", "end", "cbegin", "cend", "rbegin", "rend", "data", "clear", "pop_back", "sort"}));
    }

    // whether the variable may move to another element
    bool mayMove() const { return place_ ? place_->isCursor : subject_ == Subject::container && isIterator(); }

    bool isIterator() const {
        return isVariable_ && (type_->isPointerType() || (type_->isRecordType() && !isContainer(type_)));
    }

    // a member next to the one that the size is about
    bool isElsewhere(Part const &part) const {
        auto const [mine, other] = std::ranges::mismatch(members_, part.members);
        return part.isKnown && mine != members_.end() && other != part.members.end();
    }

    // Whether the function may write through a reference or pointer to a constant of this type after all. An object can
    // be written through a reference to a part of it.
    bool isCastAway(QualType type) const {
        if (!castAway_)
            findCastAway(function_, castAway_.emplace());
        type = type.getCanonicalType().getUnqualifiedType();
        return std::ranges::any_of(
            *castAway_, [&](QualType other) { return other.isNull() || other == type || !type->isArithmeticType(); });
    }

    // whether nothing can be done with a value of this type, or with a constant reference to one, that changes the size
    bool isHarmless(QualType type) const {
        if (type->isDependentType())
            return false;
        if (subject_ == Subject::content)
            return isConstantAllTheWay(type) && (type->isArithmeticType() || !isCastAway(type));
        auto const *record = type->getAsCXXRecordDecl();
        return !record || (record->hasDefinition() && !record->hasMutableFields());
    }

    // whether nothing can be written through the member that the size is about, if the object is constant
    bool isConstantMember(QualType object) const {
        auto const *record = object->getAsCXXRecordDecl();
        return record && !members_.empty() && std::ranges::any_of(record->fields(), [&](FieldDecl const *field) {
                   return field->getName() == members_.front() && !field->isMutable() &&
                          isConstantAllTheWay(field->getType());
               });
    }

    // whether the size is safe whatever is done with `e`; `parents` are the ones around it
    bool isSafe(Expr const *e, Part const &part, std::size_t parents) const {
        if (part.isPointer) {
            QualType const object = e->getType()->getPointeeType();
            while (parents > 0 && isa<ParenExpr, ImplicitCastExpr>(parents_[parents - 1]))
                --parents;
            bool const isCast = parents > 0 && isa<ExplicitCastExpr>(parents_[parents - 1]) &&
                                !isa<CXXStaticCastExpr>(parents_[parents - 1]); // which keeps a `const`
            return !isCast && object.isConstQualified() && (isHarmless(object) || isConstantMember(object)) &&
                   !isCastAway(object);
        }
        if (isElsewhere(part) || isBesidePlace(part, e->getType()))
            return true;
        if (subject_ == Subject::number && part.isBehind)
            return true;
        if (subject_ == Subject::container && (part.isBehind || part.isElement))
            return true;
        while (parents > 0 && isa<ParenExpr, ImplicitCastExpr>(parents_[parents - 1]))
            --parents;
        bool const isCast = parents > 0 && isa<ExplicitCastExpr>(parents_[parents - 1]); // can remove a `const`
        if (!e->isGLValue())
            return isHarmless(e->getType()) && !(isCast && e->getType()->isPointerType());
        bool const isKept =
            isHarmless(e->getType()) || (place_ && part.steps.empty() && isConstantMember(e->getType()));
        return e->getType().isConstQualified() && !isCast && isKept && !isCastAway(e->getType());
    }

    // Whether the use `e` of the variable leaves the size alone: follow what becomes of it.
    bool isRead(Expr const *e) const {
        Part part;
        part.isPointer = isa<CXXThisExpr>(e);
        for (std::size_t i = parents_.size();; --i) {
            if (isSafe(e, part, i))
                return true;
            if (i == 0)
                return false;
            Stmt const *parent = parents_[i - 1];
            if (isa<CompoundStmt>(parent)) // not used
                return true;
            if (auto const *loop = dyn_cast<CXXForRangeStmt>(parent))
                return isReadByLoop(loop, e, part);
            auto const *outer = dyn_cast<Expr>(parent);
            if (!outer)
                return false;
            if (auto const *member = dyn_cast<MemberExpr>(outer)) {
                auto const *field = dyn_cast<FieldDecl>(member->getMemberDecl());
                if (!field) {
                    auto const *call = i > 1 ? dyn_cast<CXXMemberCallExpr>(parents_[i - 2]) : nullptr;
                    if (member->isArrow() && !part.isPointer)
                        part.steps.emplace_back("*");
                    if (call && isHarmlessCall(call->getMethodDecl(), part))
                        return true;
                    if (!call || !onlySelects(call->getMethodDecl()))
                        return false;
                    if (isOneOf(call->getMethodDecl(), {"at", "front", "back"}))
                        part.steps.emplace_back("[]");
                    else if (isOneOf(call->getMethodDecl(), {"value"}))
                        part.steps.emplace_back("*");
                    part.isElement = true;
                    e = call;
                    --i;
                    continue;
                }
                if (member->isArrow() && !std::exchange(part.isPointer, false)) {
                    part.isBehind = true;
                    part.steps.emplace_back("*");
                }
                part.steps.push_back(field->getNameAsString());
                part.isInUnion = part.isInUnion || field->getParent()->isUnion();
                if (field->getParent()->isUnion() || !field->getIdentifier())
                    part.isKnown = false;
                if (part.isKnown && !part.isBehind && !part.isElement)
                    part.members.push_back(field->getNameAsString());
                part.isKnown = part.isKnown && !part.isBehind && !part.isElement;
            } else if (auto const *call = dyn_cast<CallExpr>(outer)) {
                if (isReadByCall(call, e))
                    return true;
                auto const *op = dyn_cast<CXXOperatorCallExpr>(call);
                bool const isAtElement = op && place_ && place_->isCursor && part.steps.empty() &&
                                         llvm::is_contained({OO_Star, OO_Arrow, OO_Subscript}, op->getOperator());
                if (op && op->getArg(0) == e &&
                    (isAtElement || onlySelects(dyn_cast_or_null<CXXMethodDecl>(op->getDirectCallee())))) {
                    part.isElement = true;
                    if (op->getOperator() != OO_Arrow) // which is followed by a member
                        part.steps.emplace_back(op->getOperator() == OO_Star ? "*" : "[]");
                } else if (movedFrom(call) != e)
                    return false;
            } else if (auto const *unary = dyn_cast<UnaryOperator>(outer)) {
                if (unary->isIncrementDecrementOp())
                    return mayMove() && part.steps.empty();
                if (unary->getOpcode() == UO_AddrOf)
                    return isAddressOfConstant(i - 1);
                if (unary->getOpcode() != UO_Deref)
                    return false;
                if (!std::exchange(part.isPointer, false)) {
                    part.isBehind = true;
                    part.steps.emplace_back("*");
                }
            } else if (auto const *binary = dyn_cast<BinaryOperator>(outer)) {
                if (binary->isAssignmentOp()) // an iterator that moves stays in its container
                    return binary->isCompoundAssignmentOp() && mayMove() && part.steps.empty() && binary->getLHS() == e;
                if (e->isGLValue() && !e->isTypeDependent()) // in a template, it is not known yet that it is read
                    return false;
                if (binary->isComparisonOp() || (binary->isAdditiveOp() && !binary->getType()->isPointerType()))
                    return true;
                if (!binary->isAdditiveOp())
                    return false;
            } else if (isa<ArraySubscriptExpr>(outer)) {
                part.isBehind = true;
                part.steps.emplace_back("[]");
            } else if (auto const *conditional = dyn_cast<ConditionalOperator>(outer)) {
                if (conditional->getCond() == e)
                    return false;
            } else if (auto const *cast = dyn_cast<CastExpr>(outer)) {
                if (cast->getCastKind() == CK_ToVoid)
                    return true;
                if (!isa<ImplicitCastExpr>(cast) || !isKnownCast(cast))
                    return false;
            } else if (!isa<ParenExpr, FullExpr, MaterializeTemporaryExpr, CXXBindTemporaryExpr>(outer)) {
                return false;
            }
            e = outer;
        }
    }

    bool isKnownCast(CastExpr const *cast) const {
        switch (cast->getCastKind()) {
        case CK_LValueToRValue:
        case CK_NoOp:
        case CK_DerivedToBase:
        case CK_UncheckedDerivedToBase:
            return true;
        case CK_ArrayToPointerDecay:
            return subject_ == Subject::content;
        default:
            return false;
        }
    }

    // whether a loop over `e` only reads its elements, if they matter
    bool isReadByLoop(CXXForRangeStmt const *loop, Expr const *e, Part part) const {
        part.steps.emplace_back("[]");
        if (isBesidePlace(part, loop->getLoopVariable()->getType().getNonReferenceType()))
            return true;
        if (subject_ == Subject::container)
            return true;
        auto const *record = e->getType()->getAsCXXRecordDecl();
        QualType const element = loop->getLoopVariable()->getType();
        return (e->getType()->isArrayType() || (record && record->isInStdNamespace())) &&
               (!element->isReferenceType() || element->getPointeeType().isConstQualified()) &&
               isHarmless(element.getNonReferenceType()) &&
               !(element->isReferenceType() && isCastAway(element->getPointeeType()));
    }

    // whether the address that is taken by parent `i` is only used as that of a constant
    bool isAddressOfConstant(std::size_t i) const {
        while (i > 0 && isa<ParenExpr>(parents_[i - 1]))
            --i;
        auto const *cast = i > 0 ? dyn_cast<ImplicitCastExpr>(parents_[i - 1]) : nullptr;
        if (!cast || cast->getCastKind() != CK_NoOp || !cast->getType()->isPointerType())
            return false;
        QualType const pointee = cast->getType()->getPointeeType();
        for (--i; i > 0 && isa<ParenExpr>(parents_[i - 1]);)
            --i;
        return pointee.isConstQualified() && isHarmless(pointee) && !isCastAway(pointee) &&
               !(i > 0 && isa<ExplicitCastExpr>(parents_[i - 1]));
    }

    // whether `call` takes `e` without changing the size
    bool isReadByCall(CallExpr const *call, Expr const *e) const {
        if (mayMove() && (!place_ || isa<DeclRefExpr>(e->IgnoreParenImpCasts()))) {
            auto const *op = dyn_cast<CXXOperatorCallExpr>(call);
            if (op && place_ && op->isComparisonOp())
                return true;
            if (op && op->getArg(0) == e)
                return op->getOperator() == OO_PlusPlus || op->getOperator() == OO_MinusMinus ||
                       op->getOperator() == OO_PlusEqual || op->getOperator() == OO_MinusEqual;
            if (movedFrom(call) == e) // moving from an iterator is copying it
                return true;
            auto const *callee = call->getDirectCallee();
            return callee && callee->isInStdNamespace() && isOneOf(callee, {"advance"});
        }
        if (isRangeAccess(call, e))
            return true;
        auto const *member = dyn_cast<CXXMemberCallExpr>(call);
        return member && isHarmless(e->getType()) && copiesIntoElement(member->getMethodDecl());
    }

    // Whether `call` is to a standard function that takes any range, but can only read or write its elements:
    // `std::ranges::size(v)`, `std::begin(v)`, `std::ranges::sort(v)`.
    bool isRangeAccess(CallExpr const *call, Expr const *e) const {
        NamedDecl const *callee = call->getDirectCallee();
        bool isInRanges = false;
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(call); op && op->getOperator() == OO_Call) {
            auto const *object = dyn_cast<DeclRefExpr>(op->getArg(0)->IgnoreParenImpCasts());
            callee = object && op->getArg(0) != e ? object->getDecl() : nullptr;
            for (auto const *dc = callee ? callee->getDeclContext() : nullptr; dc; dc = dc->getParent())
                if (auto const *space = dyn_cast<NamespaceDecl>(dc); space && isOneOf(space, {"ranges"}))
                    isInRanges = isInRanges || space->isInStdNamespace();
        }
        if (!callee || !(isInRanges || callee->isInStdNamespace()) || isa<CXXMethodDecl>(callee))
            return false;
        if (isOneOf(callee, {"size", "ssize", "empty"}))
            return true;
        return subject_ == Subject::container &&
               (isInRanges ? !isOneOf(callee, {"swap"}) : isOneOf(callee, {"begin", "end", "data"}));
    }

    // Whether the arguments of a member function of a standard container are only copied into a new element. That is so
    // for numbers and for the arguments of a thread; the constructor of another type can do anything with them.
    static bool copiesIntoElement(CXXMethodDecl const *method) {
        auto const *container = method ? dyn_cast<ClassTemplateSpecializationDecl>(method->getParent()) : nullptr;
        if (!container || !container->isInStdNamespace() || !isOneOf(container, {"vector", "deque", "list"}) ||
            !isOneOf(method, {"emplace", "emplace_back", "emplace_front"}))
            return false;
        QualType const element = container->getTemplateArgs().get(0).getAsType();
        auto const *record = element->getAsCXXRecordDecl();
        return element->isArithmeticType() ||
               (record && record->isInStdNamespace() && isOneOf(record, {"thread", "jthread"}));
    }

    // whether a member function of a standard class gives access to elements, and does nothing else
    static bool onlySelects(CXXMethodDecl const *method) {
        if (!method || !method->getParent()->isInStdNamespace())
            return false;
        switch (method->getOverloadedOperator()) {
        case OO_Subscript:
        case OO_Arrow:
        case OO_Star:
            return true;
        default:
            return isOneOf(method, {"begin", "end", "rbegin", "rend", "data", "at", "front", "back", "get", "value"});
        }
    }
};

} // namespace

// Whether `size`, which depends on `variable`, may differ in `body` from what it is at the start of it. If that is not
// the whole body of a function, `function` is. Without `variable`, `size` is a number in the current object.
export bool mayChange(Symbol const &size, ValueDecl const *variable, Stmt const *body, Stmt const *function = nullptr) {
    return !Uses{size, variable, function ? function : body}.areReads(body);
}

// The same for what is stored at `place`. If the variable is a cursor, for the elements that it goes along.
export bool mayChange(Place const &place, Stmt const *body, Stmt const *function) {
    return !Uses{place, function}.areReads(body);
}

} // namespace csa
