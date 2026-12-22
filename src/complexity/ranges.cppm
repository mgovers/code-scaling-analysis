// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What an expression ranges over: the container behind a range or iterator, and the sizes in a loop bound. This is
// about the expression only; what a size amounts to inside enclosing loops is up to csa.loops.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>
#include <vector>

export module csa.ranges;

import csa.polynomial;
import csa.symbols;
import csa.changes;

using namespace clang;

namespace csa {

// something with a size: the elements of a container (count), or a number (plain)
export struct Range {
    SizeKind kind;
    Expr const *what;
};

// what `e` is a copy or implicit conversion of; an object that is constructed explicitly (`IdxRange{3}`) is itself
export Expr const *withoutCopies(Expr const *e) {
    e = e->IgnoreImplicit()->IgnoreParenImpCasts();
    while (auto const *construct = dyn_cast<CXXConstructExpr>(e)) {
        if (construct->getNumArgs() != 1 || isa<CXXTemporaryObjectExpr>(construct))
            break;
        e = construct->getArg(0)->IgnoreImplicit()->IgnoreParenImpCasts();
    }
    return e;
}

// `v` in `v.f()` or `f(v)`, if the name of f is one of `names`. Also if the call is dependent (inside a template).
Expr const *subjectOf(Expr const *e, std::initializer_list<char const *> names) {
    auto const *call = dyn_cast<CallExpr>(e);
    if (!call || isa<CXXOperatorCallExpr>(call))
        return nullptr;
    auto isNamed = [&](DeclarationName name) { return std::ranges::contains(names, name.getAsString()); };
    Expr const *callee = call->getCallee()->IgnoreParenImpCasts();
    if (call->getNumArgs() == 0) {
        if (auto const *m = dyn_cast<MemberExpr>(callee))
            return isNamed(m->getMemberDecl()->getDeclName()) ? m->getBase() : nullptr;
        if (auto const *m = dyn_cast<CXXDependentScopeMemberExpr>(callee))
            return isNamed(m->getMember()) && !m->isImplicitAccess() ? m->getBase() : nullptr;
    } else if (call->getNumArgs() == 1) {
        if (auto const *f = dyn_cast<DeclRefExpr>(callee))
            return isNamed(f->getDecl()->getDeclName()) ? call->getArg(0) : nullptr;
        if (auto const *f = dyn_cast<UnresolvedLookupExpr>(callee))
            return isNamed(f->getName()) ? call->getArg(0) : nullptr;
    }
    return nullptr;
}

// whether `e` is a local variable that starts at a constant that is not negative, as the counter of a loop does
bool isCounter(Expr const *e, ASTContext const &ctx) {
    auto const *ref = dyn_cast<DeclRefExpr>(e->IgnoreParenImpCasts());
    auto const *var = ref ? dyn_cast<VarDecl>(ref->getDecl()) : nullptr;
    if (!var || isa<ParmVarDecl>(var) || !var->hasInit() || var->getInit()->isValueDependent())
        return false;
    auto const start = var->getInit()->getIntegerConstantExpr(ctx);
    return start && !start->isNegative();
}

namespace {

bool isCompileTimeConstant(Expr const *e) {
    auto const *ref = dyn_cast<DeclRefExpr>(e->IgnoreParenImpCasts());
    if (!ref)
        return false;
    if (isa<NonTypeTemplateParmDecl>(ref->getDecl()))
        return true;
    auto const *var = dyn_cast<VarDecl>(ref->getDecl());
    return var && var->isConstexpr();
}

// `it` in `it + n`, `n + it` and `it - n`, if n is a number: the sum of two containers is not an offset from the first.
// `isNumber` tells whether an operand is one.
Expr const *offsetFrom(Expr const *e, auto const &isNumber) {
    Expr const *lhs = nullptr;
    Expr const *rhs = nullptr;
    bool isSum = false;
    if (auto const *bin = dyn_cast<BinaryOperator>(e); bin && bin->isAdditiveOp()) {
        lhs = bin->getLHS();
        rhs = bin->getRHS();
        isSum = bin->getOpcode() == BO_Add;
    } else if (auto const *op = dyn_cast<CXXOperatorCallExpr>(e);
               op && op->getNumArgs() == 2 && (op->getOperator() == OO_Plus || op->getOperator() == OO_Minus)) {
        lhs = op->getArg(0);
        rhs = op->getArg(1);
        isSum = op->getOperator() == OO_Plus;
    }
    if (!lhs)
        return nullptr;
    if (isNumber(rhs))
        return lhs;
    return isSum && isNumber(lhs) ? rhs : nullptr;
}

bool isInteger(Expr const *e) {
    return !e->isTypeDependent() && e->getType().getNonReferenceType()->isIntegralOrEnumerationType();
}

// whether an object of this type has a size of its own; a reference is another name for something that has
bool isContainer(QualType type) {
    auto const *record = type->getAsCXXRecordDecl();
    if (!record || !record->hasDefinition())
        return false;
    DeclarationName const begin = &record->getASTContext().Idents.get("begin");
    auto hasBegin = [&](CXXRecordDecl const *r) { return !r->lookup(begin).empty(); };
    return hasBegin(record) || !record->forallBases([&](CXXRecordDecl const *base) { return !hasBegin(base); });
}

// The container that `e` is an iterator of, or null: look through local iterator variables, offsets and
// begin()/end()/data() (`first = v.begin() + 2`, `v.end()`, `std::begin(v)`).
Expr const *iteratedContainer(Expr const *e, int depth = 0) {
    if (depth > 8)
        return nullptr;
    e = withoutCopies(e);
    // inside a template the type of an offset may not be known: what is left has to turn out to be an iterator
    if (auto const *base = offsetFrom(e, [](Expr const *n) { return n->isTypeDependent() || isInteger(n); }))
        return iteratedContainer(base, depth + 1);
    if (auto const *container = subjectOf(e, {"begin", "end", "cbegin", "cend", "data"}))
        return withoutCopies(container);
    if (auto const *ref = dyn_cast<DeclRefExpr>(e))
        if (auto const *var = dyn_cast<VarDecl>(ref->getDecl());
            var && !isa<ParmVarDecl>(var) && var->hasInit() && !isContainer(var->getType()))
            return iteratedContainer(var->getInit(), depth + 1);
    return nullptr;
}

} // namespace

// What a range, or an iterator into one, ranges over. A local container is itself, not what it was initialized with.
export Range describeRange(Expr const *e) {
    if (auto const *container = iteratedContainer(e))
        return {SizeKind::count, container};
    e = withoutCopies(e);
    while (auto const *base = offsetFrom(e, isInteger)) // a pointer that is not known to point into a container
        e = withoutCopies(base);
    return {SizeKind::count, e};
}

// The strings that `e` puts together (`a` and `b` in `a + "." + b`), or nothing if it is not such a sum. What does not
// scale with the input, a literal or a single character, is left out.
export std::optional<std::vector<Expr const *>> concatenated(Expr const *e) {
    auto const *op = dyn_cast<CXXOperatorCallExpr>(withoutCopies(e));
    if (!op || op->getOperator() != OO_Plus || op->getNumArgs() != 2 || !op->getDirectCallee() ||
        !op->getDirectCallee()->isInStdNamespace())
        return std::nullopt;
    std::vector<Expr const *> strings;
    for (auto const *operand : op->arguments()) {
        if (auto nested = concatenated(operand))
            strings.append_range(*nested);
        else if (!isInteger(operand) && !isa<StringLiteral>(operand->IgnoreParenImpCasts()))
            strings.push_back(operand);
    }
    return strings;
}

// The value of a constant as a number of iterations: at least 1. A compile-time constant that cannot be evaluated yet
// (template parameter, constexpr member of a template) does not scale with the input, so it is 1 as well, and so is a
// fraction.
export std::optional<long> constantSize(Expr const *e, ASTContext const &ctx) {
    if (!e->isValueDependent()) {
        if (auto const value = e->getIntegerConstantExpr(ctx))
            return std::max<long>(value->getSExtValue(), 1);
        if (e->getType()->isRealFloatingType() && e->isEvaluatable(ctx))
            return 1;
    }
    return isCompileTimeConstant(e) ? std::optional<long>(1) : std::nullopt;
}

// The size of a bound or an argument, up to a constant offset: an arithmetic expression becomes a polynomial, in which
// `sizeOf` gives the size of everything that is not arithmetic. A difference is at most what is subtracted from, unless
// something negative is subtracted: that is only taken into account if the code says so.
export template <class SizeOf> Poly sizeOfValue(Expr const *e, ASTContext const &ctx, SizeOf const &sizeOf) {
    e = e->IgnoreParenImpCasts();
    if (auto const constant = constantSize(e, ctx))
        return Poly::constant(*constant);
    if (auto const *cast = dyn_cast<ExplicitCastExpr>(e);
        cast && (cast->isTypeDependent() || cast->getType()->isIntegralOrEnumerationType()))
        if (auto const *from = cast->getSubExpr(); from->isTypeDependent() || from->getType()->isArithmeticType())
            return sizeOfValue(from, ctx, sizeOf);
    auto negated = [](Expr const *operand) -> Expr const * {
        auto const *minus = dyn_cast<UnaryOperator>(operand->IgnoreParenImpCasts());
        return minus && minus->getOpcode() == UO_Minus ? minus->getSubExpr() : nullptr;
    };
    if (auto const *operand = negated(e))
        return sizeOfValue(operand, ctx, sizeOf);
    if (auto const *bin = dyn_cast<BinaryOperator>(e); bin && !bin->getLHS()->getType()->isPointerType()) {
        auto isConstant = [&](Expr const *operand) {
            return constantSize(operand->IgnoreParenImpCasts(), ctx).has_value();
        };
        auto size = [&](Expr const *operand) { return sizeOfValue(operand, ctx, sizeOf); };
        switch (bin->getOpcode()) {
        case BO_Add:
            if (isConstant(bin->getLHS()))
                return size(bin->getRHS());
            if (isConstant(bin->getRHS()))
                return size(bin->getLHS());
            return size(bin->getLHS()) + size(bin->getRHS());
        case BO_Sub:
            // it scales with the input only if this is a way to negate (`0 - first`)
            if (isConstant(bin->getLHS()) && !isCounter(bin->getRHS(), ctx))
                return size(bin->getRHS());
            if (auto const *added = negated(bin->getRHS()); added && !isConstant(added))
                return size(bin->getLHS()) + size(added);
            return size(bin->getLHS());
        case BO_Mul:
            return size(bin->getLHS()) * size(bin->getRHS());
        case BO_Div:
            if (isConstant(bin->getRHS()))
                return size(bin->getLHS());
            break;
        default:
            break;
        }
    }
    // `size()` of the current object is left as it is: `count(this)` would seem to be about the object of a caller
    if (auto const *container = subjectOf(e, {"size", "ssize", "length"}); container && !isa<CXXThisExpr>(container))
        return sizeOf(Range{SizeKind::count, container->IgnoreParenImpCasts()});
    return sizeOf(Range{SizeKind::plain, e});
}

// The expression that a local variable has the value of, or refers to, as long as it exists: its initializer, unless
// the variable may change in `body`, the body of its function. What the initializer depends on may still change.
export Expr const *fixedValue(VarDecl const *variable, Stmt const *body, Symbols &symbols) {
    if (isa<ParmVarDecl>(variable) || variable->isCXXForRangeDecl() || !variable->hasInit())
        return nullptr;
    QualType const type = variable->getType();
    bool const fixed = type->isReferenceType() || type.isConstQualified() ||
                       (type->isIntegralOrEnumerationType() &&
                        !mayChange(Symbol{SizeKind::plain, symbols.name(variable)}, variable, body, symbols));
    return fixed ? withoutCopies(variable->getInit()) : nullptr;
}

} // namespace csa
