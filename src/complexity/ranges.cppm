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
#include "llvm/ADT/APFloat.h"

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <set>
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

// what is known about the sign of variables
export class Signs {
  public:
    // Look for variables that only count up from a constant that is not negative, in `f`: those never are negative. A
    // variable that is declared before the loop can have been anything since.
    void addCounters(ForStmt const *f, ASTContext const &ctx) {
        auto const *init = dyn_cast_or_null<DeclStmt>(f->getInit());
        if (!init)
            return;
        for (auto const *decl : init->decls()) {
            auto const *variable = dyn_cast<VarDecl>(decl);
            if (!variable || !variable->hasInit() || variable->getType()->isReferenceType() ||
                variable->getInit()->isValueDependent())
                continue;
            auto const start = variable->getInit()->getIntegerConstantExpr(ctx);
            Symbol const value{SizeKind::plain, {variable->getNameAsString()}};
            auto isOnlyRead = [&](Stmt const *s) { return !mayChange(value, variable, s); };
            if (start && !start->isNegative() && isOnlyRead(f->getCond()) && isOnlyRead(f->getBody()) &&
                std::ranges::all_of(init->decls(),
                                    [&](Decl const *other) {
                                        auto const *next = dyn_cast<VarDecl>(other);
                                        return !next || isOnlyRead(next->getInit());
                                    }) &&
                countsUp(f->getInc(), variable, isOnlyRead, ctx))
                counters_.insert(variable);
        }
    }
    bool isCounter(Expr const *e) const {
        auto const *ref = dyn_cast<DeclRefExpr>(e->IgnoreParenImpCasts());
        return ref && counters_.contains(ref->getDecl());
    }

    // A size that stands for the negative of `e`: what is filled in for the variables in it can have either sign.
    void addNegated(Stmt const *e) {
        if (auto const *ref = dyn_cast_or_null<DeclRefExpr>(e))
            negated_.insert(ref->getDecl());
        if (e)
            for (auto const *child : e->children())
                addNegated(child);
    }
    bool isNegated(ValueDecl const *variable) const { return negated_.contains(variable); }

  private:
    std::set<ValueDecl const *> counters_;
    std::set<ValueDecl const *> negated_;

    // whether `e`, the last part of a `for`, does not do anything else to `variable`: `++i`, `i += 2, ++j`
    static bool countsUp(Expr const *e, VarDecl const *variable, auto const &isOnlyRead, ASTContext const &ctx) {
        if (isOnlyRead(e))
            return true;
        e = e->IgnoreParens();
        auto isVariable = [&](Expr const *operand) {
            auto const *ref = dyn_cast<DeclRefExpr>(operand->IgnoreParens());
            return ref && ref->getDecl() == variable;
        };
        if (auto const *unary = dyn_cast<UnaryOperator>(e))
            return unary->isIncrementOp() && isVariable(unary->getSubExpr());
        auto const *bin = dyn_cast<BinaryOperator>(e);
        if (!bin)
            return false;
        if (bin->getOpcode() == BO_Comma)
            return countsUp(bin->getLHS(), variable, isOnlyRead, ctx) &&
                   countsUp(bin->getRHS(), variable, isOnlyRead, ctx);
        if (bin->getOpcode() != BO_AddAssign || !isVariable(bin->getLHS()) || bin->getRHS()->isValueDependent())
            return false;
        auto const step = bin->getRHS()->getIntegerConstantExpr(ctx);
        return step && !step->isNegative();
    }
};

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
// `sizeOf` gives the size of everything that is not arithmetic. What is subtracted makes a value smaller, so a
// difference is at most what is subtracted from, unless the code shows that it subtracts something negative.
template <class SizeOf> class ValueSize {
  public:
    ValueSize(ASTContext const &ctx, SizeOf const &sizeOf, Signs &signs) : ctx_(ctx), sizeOf_(sizeOf), signs_(signs) {}

    Poly size(Expr const *e) const {
        e = e->IgnoreParenImpCasts();
        if (auto const constant = constantSize(e, ctx_))
            return Poly::constant(*constant);
        if (auto const *value = sameValue(e))
            return size(value);
        if (auto const *unary = dyn_cast<UnaryOperator>(e); unary && unary->getOpcode() == UO_Minus)
            return sizeOfNegative(unary->getSubExpr());
        if (auto const *bin = arithmetic(e)) {
            Expr const *lhs = bin->getLHS();
            Expr const *rhs = bin->getRHS();
            switch (bin->getOpcode()) {
            case BO_Add:
                if (isConstant(lhs))
                    return size(rhs);
                if (isConstant(rhs))
                    return size(lhs);
                return size(lhs) + size(rhs);
            case BO_Sub: {
                auto const added = negative(rhs);
                if (!isConstant(lhs))
                    return added ? size(lhs) + *added : size(lhs);
                if (added)
                    return *added;
                // it scales with the input only if this is a way to negate (`0 - first`)
                if (signs_.isCounter(rhs))
                    return size(lhs);
                return sizeOfNegative(rhs);
            }
            case BO_Mul: {
                if (isNegativeConstant(lhs))
                    return sizeOfNegative(rhs);
                if (isNegativeConstant(rhs))
                    return sizeOfNegative(lhs);
                Poly const product = size(lhs) * size(rhs);
                auto const minusLhs = negative(lhs);
                auto const minusRhs = negative(rhs);
                return minusLhs && minusRhs ? product + *minusLhs * *minusRhs : product;
            }
            case BO_Div:
                if (isConstant(rhs))
                    return isNegativeConstant(rhs) ? sizeOfNegative(lhs) : size(lhs);
                break;
            default:
                break;
            }
        }
        // `size()` of the current object is left as it is: `count(this)` would seem to be about the object of a caller
        if (auto const *container = subjectOf(e, {"size", "ssize", "length"});
            container && !isa<CXXThisExpr>(container))
            return sizeOf_(Range{SizeKind::count, container->IgnoreParenImpCasts()});
        return sizeOf_(Range{SizeKind::plain, e});
    }

    // the size of `e` or `-e`, whichever is larger
    Poly sizeOfEither(Expr const *e) const {
        signs_.addNegated(e);
        auto const other = negative(e);
        return other ? size(e) + *other : size(e);
    }

  private:
    ASTContext const &ctx_;
    SizeOf const &sizeOf_;
    Signs &signs_;

    bool isConstant(Expr const *e) const { return constantSize(e->IgnoreParenImpCasts(), ctx_).has_value(); }

    bool isNegativeConstant(Expr const *e) const {
        if (e->isValueDependent())
            return false;
        if (auto const value = e->getIntegerConstantExpr(ctx_))
            return value->isNegative();
        llvm::APFloat value{0.0};
        return e->getType()->isRealFloatingType() && e->EvaluateAsFloat(value, ctx_) && value.isNegative();
    }

    // `x` in `static_cast<int>(x)` and `+x`
    static Expr const *sameValue(Expr const *e) {
        if (auto const *cast = dyn_cast<ExplicitCastExpr>(e);
            cast && (cast->isTypeDependent() || cast->getType()->isIntegralOrEnumerationType()))
            if (auto const *from = cast->getSubExpr(); from->isTypeDependent() || from->getType()->isArithmeticType())
                return from;
        auto const *unary = dyn_cast<UnaryOperator>(e);
        return unary && unary->getOpcode() == UO_Plus ? unary->getSubExpr() : nullptr;
    }

    static BinaryOperator const *arithmetic(Expr const *e) {
        auto const *bin = dyn_cast<BinaryOperator>(e);
        return bin && !bin->getLHS()->getType()->isPointerType() ? bin : nullptr;
    }

    // the size of `-e`, if that is all there is: then `e` has to be negative for it to matter
    Poly sizeOfNegative(Expr const *e) const {
        if (auto value = negative(e))
            return *std::move(value);
        signs_.addNegated(e);
        return size(e);
    }

    // The size of `-e` as far as the code shows that it can be positive, up to a constant: at most `hi` for the
    // negative of `lo - hi`, and nothing for that of `n`.
    std::optional<Poly> negative(Expr const *e) const {
        e = e->IgnoreParenImpCasts();
        if (isConstant(e))
            return std::nullopt;
        if (auto const *value = sameValue(e))
            return negative(value);
        if (auto const *unary = dyn_cast<UnaryOperator>(e); unary && unary->getOpcode() == UO_Minus)
            return size(unary->getSubExpr());
        auto const *bin = arithmetic(e);
        if (!bin)
            return std::nullopt;
        Expr const *lhs = bin->getLHS();
        Expr const *rhs = bin->getRHS();
        auto sum = [](std::optional<Poly> const &a, std::optional<Poly> const &b) {
            return a && b ? std::optional(*a + *b) : a ? a : b;
        };
        switch (bin->getOpcode()) {
        case BO_Add:
            return sum(negative(lhs), negative(rhs));
        case BO_Sub: // the sides swap
            return isConstant(rhs) ? negative(lhs) : sum(size(rhs), negative(lhs));
        case BO_Mul: {
            if (isNegativeConstant(lhs))
                return size(rhs);
            if (isNegativeConstant(rhs))
                return size(lhs);
            auto const minusLhs = negative(lhs);
            auto const minusRhs = negative(rhs);
            return sum(minusLhs ? std::optional(*minusLhs * size(rhs)) : std::nullopt,
                       minusRhs ? std::optional(size(lhs) * *minusRhs) : std::nullopt);
        }
        case BO_Div:
            if (isConstant(rhs))
                return isNegativeConstant(rhs) ? size(lhs) : negative(lhs);
            return std::nullopt;
        default:
            return std::nullopt;
        }
    }
};

// `isNegated`: it is filled in for a variable that is negated, see Signs::addNegated
export template <class SizeOf>
Poly sizeOfValue(Expr const *e, ASTContext const &ctx, SizeOf const &sizeOf, Signs &signs, bool isNegated = false) {
    ValueSize<SizeOf> const value{ctx, sizeOf, signs};
    return isNegated ? value.sizeOfEither(e) : value.size(e);
}

// The expression that a local variable has the value of, or refers to, as long as it exists: its initializer, unless
// the variable may change in `body`, the body of its function. What the initializer depends on may still change.
export Expr const *fixedValue(VarDecl const *variable, Stmt const *body, Symbols &symbols) {
    if (isa<ParmVarDecl>(variable) || variable->isCXXForRangeDecl() || !variable->hasInit())
        return nullptr;
    QualType const type = variable->getType();
    bool const fixed = type->isReferenceType() || type.isConstQualified() ||
                       (type->isIntegralOrEnumerationType() &&
                        !mayChange(Symbol{SizeKind::plain, symbols.name(variable)}, variable, body));
    return fixed ? withoutCopies(variable->getInit()) : nullptr;
}

} // namespace csa
