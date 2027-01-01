// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// From where to where a range goes that is made from its two ends, such as `std::span{first, last}` or a class of the
// analyzed code. For such a class that follows from its code: only the forms that are written out here are known.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclFriend.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <set>
#include <utility>
#include <vector>

export module csa.index_ranges;

import csa.changes;
import csa.ranges;

using namespace clang;

namespace csa {

export bool isOneOf(CXXRecordDecl const *record, std::initializer_list<StringRef> names) {
    return isOfLibrary(record) && record->getIdentifier() && std::ranges::contains(names, record->getName());
}

// `e` without its conversions, or null if one is to a type that is too short, where different numbers become the same
export Expr const *withoutConversions(Expr const *e, ASTContext const &ctx) {
    e = e->IgnoreParens();
    while (true) {
        if (auto const *full = dyn_cast<FullExpr>(e)) {
            e = full->getSubExpr()->IgnoreParens();
        } else if (auto const *temporary = dyn_cast<MaterializeTemporaryExpr>(e)) {
            e = temporary->getSubExpr()->IgnoreParens();
        } else if (auto const *cast = dyn_cast<CastExpr>(e)) {
            QualType const type = cast->getType();
            if (!type->isDependentType() && !type->isPointerType() &&
                (!type->isIntegerType() || ctx.getIntWidth(type) < 32))
                return nullptr;
            e = cast->getSubExpr()->IgnoreParens();
        } else {
            return e;
        }
    }
}

namespace {

// `C{...}` without what is around it, or null if that makes another class of it
Expr const *construction(Expr const *e) {
    QualType const type = e->getType().getNonReferenceType();
    e = withoutCopies(e);
    while (auto const *cast = dyn_cast<CXXFunctionalCastExpr>(e))
        e = withoutCopies(cast->getSubExpr());
    return e->getType()->isDependentType() ||
                   e->getType().getCanonicalType().getUnqualifiedType() == type.getCanonicalType().getUnqualifiedType()
               ? e
               : nullptr;
}

// `e` without conversions and copies that keep its value, or null if there is another conversion
Expr const *sameValue(Expr const *e, ASTContext const &ctx) {
    while (e) {
        if (auto const *standard = dyn_cast<CXXDefaultInitExpr>(e))
            e = standard->getExpr();
        else if (auto const *list = dyn_cast<InitListExpr>(e); list && list->getNumInits() == 1)
            e = list->getInit(0);
        else if (auto const *made = dyn_cast<CXXConstructExpr>(e);
                 made && made->getConstructor()->isCopyOrMoveConstructor())
            e = made->getArg(0);
        else if (auto const *same = movedFrom(e))
            e = same;
        else if (auto const *inner = withoutConversions(e, ctx); inner != e)
            e = inner;
        else
            break;
    }
    return e;
}

// the member of the current object that `e` is, or null; a bit-field can be shorter than what it is made from
FieldDecl const *ownMember(Expr const *e, ASTContext const &ctx) {
    auto const *member = e ? dyn_cast_or_null<MemberExpr>(sameValue(e, ctx)) : nullptr;
    auto const *field = member && isa<CXXThisExpr>(member->getBase()->IgnoreParenImpCasts())
                            ? dyn_cast<FieldDecl>(member->getMemberDecl())
                            : nullptr;
    return field && !field->isBitField() ? field : nullptr;
}

// the only member function of `record` itself with this name and number of parameters, or null
CXXMethodDecl const *onlyMethod(CXXRecordDecl const *record, DeclarationName name, unsigned parameters) {
    CXXMethodDecl const *result = nullptr;
    for (auto const *decl : record->lookup(name)) {
        auto const *method = dyn_cast<CXXMethodDecl>(decl);
        if (!method || (result && method->getNumParams() == parameters))
            return nullptr;
        if (method->getNumParams() == parameters)
            result = method;
    }
    return result;
}

// whether `function`, an `operator==` or `operator!=`, only compares the `counter` of two iterators
bool compares(FunctionDecl const *function, FieldDecl const *counter) {
    bool const isEqual = function->getOverloadedOperator() == OO_EqualEqual;
    if (function->isDefaulted())
        return isEqual;
    auto const *value = returned(function);
    value = value ? value->IgnoreParenImpCasts() : nullptr;
    if (auto const *negated = dyn_cast_or_null<UnaryOperator>(value); negated && !isEqual) { // `!(*this == other)`
        auto const *equal = dyn_cast<CXXOperatorCallExpr>(negated->getSubExpr()->IgnoreParenImpCasts());
        auto const *callee = equal && equal->getOperator() == OO_EqualEqual ? equal->getDirectCallee() : nullptr;
        return negated->getOpcode() == UO_LNot && callee && compares(callee, counter) &&
               std::ranges::all_of(equal->arguments(), [](Expr const *argument) {
                   auto const *pointed = dyn_cast<UnaryOperator>(argument->IgnoreParenImpCasts());
                   return isa<DeclRefExpr>(argument->IgnoreParenImpCasts()) ||
                          (pointed && isa<CXXThisExpr>(pointed->getSubExpr()->IgnoreParenImpCasts()));
               });
    }
    auto const isCounter = [&](Expr const *e) {
        auto const *member = dyn_cast<MemberExpr>(e->IgnoreParenImpCasts());
        return member && member->getMemberDecl() == counter;
    };
    auto const *compared = dyn_cast_or_null<BinaryOperator>(value);
    return compared && isCounter(compared->getLHS()) && isCounter(compared->getRHS()) &&
           (isEqual ? compared->getOpcode() == BO_EQ
                    : compared->getOpcode() == BO_NE || compared->getOpcode() == BO_LT);
}

// whether a loop that compares iterators of this class stops when their `counter` is the same, or before
bool stopsAtSame(CXXRecordDecl const *record, FieldDecl const *counter) {
    auto &names = record->getASTContext().DeclarationNames;
    for (auto const kind : {OO_ExclaimEqual, OO_EqualEqual}) {
        std::set<FunctionDecl const *> found;
        auto const name = names.getCXXOperatorName(kind);
        for (auto const *decl : record->lookup(name))
            found.insert(dyn_cast<FunctionDecl>(decl->getCanonicalDecl()));
        for (auto const *decl : record->friends())
            if (auto const *function = dyn_cast_or_null<FunctionDecl>(decl->getFriendDecl());
                function && function->getOverloadedOperator() == kind)
                found.insert(function->getCanonicalDecl());
        for (auto const *decl : record->getEnclosingNamespaceContext()->lookup(name)) // outside of the class
            if (auto const *function = dyn_cast<FunctionDecl>(decl);
                function && function->getNumParams() == 2 &&
                function->getParamDecl(0)->getType().getNonReferenceType()->getAsCXXRecordDecl() == record)
                found.insert(function->getCanonicalDecl());
        if (!found.empty())
            return found.size() == 1 && *found.begin() && compares(*found.begin(), counter);
    }
    return false;
}

} // namespace

// The number that an iterator of this class gives and that goes up by one each time, if that is all that it has. Null
// for any other class.
export FieldDecl const *counterOf(CXXRecordDecl const *record) {
    record = record ? record->getDefinition() : nullptr;
    if (!record || isOfLibrary(record) || record->isDependentContext() || record->isUnion() ||
        record->getNumBases() > 0 || std::ranges::distance(record->fields()) != 1)
        return nullptr;
    auto const &ctx = record->getASTContext();
    auto const *counter = *record->field_begin();
    if (!counter->getType()->isIntegerType() || ctx.getIntWidth(counter->getType()) < 32)
        return nullptr;
    auto const *get = onlyMethod(record, ctx.DeclarationNames.getCXXOperatorName(OO_Star), 0);
    auto const *next = onlyMethod(record, ctx.DeclarationNames.getCXXOperatorName(OO_PlusPlus), 0);
    if (!get || !next || ownMember(returned(get), ctx) != counter)
        return nullptr;
    QualType const given = get->getReturnType();
    if (given->isReferenceType() && !given.getNonReferenceType().isConstQualified()) // the loop can change it
        return nullptr;
    FunctionDecl const *def = nullptr;
    auto const *body = !next->isVirtual() && next->hasBody(def) ? dyn_cast<CompoundStmt>(def->getBody()) : nullptr;
    if (!body || body->body_empty() || body->size() > 2)
        return nullptr;
    auto const *step = dyn_cast<UnaryOperator>(body->body_front());
    auto const *added = dyn_cast<BinaryOperator>(body->body_front()); // `value += 1`
    auto const by =
        added && added->getOpcode() == BO_AddAssign ? added->getRHS()->getIntegerConstantExpr(ctx) : std::nullopt;
    auto const *counted = step && step->isIncrementOp() ? step->getSubExpr()
                          : by && *by == 1              ? added->getLHS()
                                                        : nullptr;
    auto const *result = body->size() == 2 ? dyn_cast<ReturnStmt>(body->body_back()) : nullptr;
    bool const isResult = body->size() == 1 || (result && !result->getRetValue()->HasSideEffects(ctx));
    return ownMember(counted, ctx) == counter && isResult && stopsAtSame(record, counter) ? counter : nullptr;
}

export using Ends = std::pair<Expr const *, Expr const *>;

namespace {

// An object that is made by a constructor
class Construction {
  public:
    Construction(CXXConstructorDecl const *constructor, std::vector<Expr const *> arguments)
        : constructor_(constructor), arguments_(std::move(arguments)), ctx_(constructor->getASTContext()) {}

    [[nodiscard]] std::optional<Ends> ends(int depth = 0) const;

    // what `member` starts with, or null if that is not known
    Expr const *valueOf(FieldDecl const *member) const {
        auto const *init =
            initializer([&](CXXCtorInitializer const *candidate) { return candidate->getMember() == member; });
        return init ? argumentFor(init) : nullptr;
    }

  private:
    CXXConstructorDecl const *constructor_;
    std::vector<Expr const *> arguments_;
    ASTContext const &ctx_;

    // the initializer for which `isWanted` holds, if the constructor does nothing else
    [[nodiscard]] Expr const *initializer(auto const &isWanted) const {
        FunctionDecl const *def = nullptr;
        if (!constructor_->hasBody(def) || def->isDependentContext())
            return nullptr;
        auto const *body = dyn_cast<CompoundStmt>(def->getBody());
        if (!body || !body->body_empty())
            return nullptr;
        Expr const *result = nullptr;
        for (auto const *candidate : cast<CXXConstructorDecl>(def)->inits())
            if (isWanted(candidate))
                result = candidate->getInit();
            else if (candidate->getInit()->HasSideEffects(ctx_))
                return nullptr;
        return result;
    }

    // what `e`, in the constructor, is for the code that calls it: an argument or a constant
    Expr const *argumentFor(Expr const *e) const {
        e = sameValue(e, ctx_);
        if (!e || (!e->isValueDependent() && e->getIntegerConstantExpr(ctx_)))
            return e;
        auto const *ref = dyn_cast<DeclRefExpr>(e);
        auto const *parameter = ref ? dyn_cast<ParmVarDecl>(ref->getDecl()) : nullptr;
        return parameter && parameter->getFunctionScopeIndex() < arguments_.size()
                   ? arguments_[parameter->getFunctionScopeIndex()]
                   : nullptr;
    }
};

std::optional<Construction> constructionOf(Expr const *e) {
    auto const *made = dyn_cast_or_null<CXXConstructExpr>(construction(e));
    if (!made)
        return std::nullopt;
    std::vector<Expr const *> arguments;
    for (auto const *argument : made->arguments()) {
        auto const *standard = dyn_cast<CXXDefaultArgExpr>(argument);
        arguments.push_back(standard ? standard->getExpr() : argument);
    }
    return Construction{made->getConstructor(), std::move(arguments)};
}

// what `member` of the object that `e` makes starts with, or null if that is not known
Expr const *valueOf(Expr const *e, FieldDecl const *member) {
    if (auto const *list = dyn_cast_or_null<InitListExpr>(construction(e))) {
        auto const *record = list->getType()->getAsCXXRecordDecl();
        return record && record == member->getParent() && record->getNumBases() == 0 && !record->isUnion() &&
                       member->getFieldIndex() < list->getNumInits()
                   ? list->getInit(member->getFieldIndex())
                   : nullptr;
    }
    auto const made = constructionOf(e);
    return made ? made->valueOf(member) : nullptr;
}

// the member of the range `record` that its `begin()` or `end()` gives, or an iterator that counts from there
FieldDecl const *endMember(CXXRecordDecl const *record, StringRef name) {
    auto &ctx = record->getASTContext();
    auto const *method = onlyMethod(record, &ctx.Idents.get(name), 0);
    auto const *value = method ? returned(method) : nullptr;
    if (!value)
        return nullptr;
    QualType const type = method->getReturnType().getNonReferenceType();
    auto const *iterator = type->getAsCXXRecordDecl();
    if (auto const *counter = counterOf(iterator))
        value = valueOf(value, counter);
    else if (!type->isPointerType() && !(iterator && isOfLibrary(iterator)))
        return nullptr;
    return ownMember(value, ctx);
}

// whether the iterators of `record` are its own
bool hasIterators(CXXRecordDecl const *record) {
    auto &names = record->getASTContext().Idents;
    return !record->lookup(&names.get("begin")).empty() || !record->lookup(&names.get("end")).empty();
}

// the ends of a range with iterators of its own; `valueOf` gives what a member of it starts with
std::optional<Ends> endsOf(CXXRecordDecl const *record, auto const &valueOf) {
    auto const *begin = endMember(record, "begin");
    auto const *end = endMember(record, "end");
    Expr const *first = begin ? valueOf(begin) : nullptr;
    Expr const *last = end ? valueOf(end) : nullptr;
    return first && last ? std::optional(Ends{first, last}) : std::nullopt;
}

std::optional<Ends> Construction::ends(int depth) const {
    auto const *record = constructor_->getParent();
    if (isOfLibrary(record))
        return arguments_.size() == 2 && isOneOf(record, {"span", "basic_string_view", "subrange", "iota_view"})
                   ? std::optional(Ends{arguments_[0], arguments_[1]})
                   : std::nullopt;
    if (depth > 8 || record->isDependentContext())
        return std::nullopt;
    if (hasIterators(record))
        return endsOf(record, [this](FieldDecl const *member) { return valueOf(member); });
    if (record->getNumBases() != 1)
        return std::nullopt;
    if (constructor_->isInheritingConstructor())
        return Construction{constructor_->getInheritedConstructor().getConstructor(), arguments_}.ends(depth + 1);
    auto const *init = initializer([](CXXCtorInitializer const *candidate) { return candidate->isBaseInitializer(); });
    auto const base = init ? constructionOf(init) : std::nullopt;
    auto const inside = base ? base->ends(depth + 1) : std::nullopt;
    if (!inside)
        return std::nullopt;
    auto const *first = argumentFor(inside->first);
    auto const *last = argumentFor(inside->second);
    return first && last ? std::optional(Ends{first, last}) : std::nullopt;
}

} // namespace

// The two arguments, or constants, that the range that `e` makes goes from and to. The second one can also be a number
// of elements, if the first one is a pointer or iterator. Nothing if it may be another range.
export std::optional<Ends> endsOf(Expr const *e) {
    if (auto const *list = dyn_cast_or_null<InitListExpr>(construction(e))) {
        auto const *record = list->getType()->getAsCXXRecordDecl();
        if (!record || isOfLibrary(record))
            return std::nullopt;
        return endsOf(record, [&](FieldDecl const *member) { return valueOf(list, member); });
    }
    auto const made = constructionOf(e);
    return made ? made->ends() : std::nullopt;
}

} // namespace csa
