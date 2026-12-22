// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Whether a size that depends on a variable can still be taken for what it was at the start of the function: how the
// function uses the variable. This does not look at the order of the statements.
module;

#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/OperationKinds.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"
#include "clang/AST/Type.h"
#include "clang/Basic/CharInfo.h"

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>

export module csa.changes;

import csa.polynomial;
import csa.symbols;

using namespace clang;

namespace csa {

namespace {

// Where a name is found, starting from its variable: `*p`, `p->n` and `p[0]` are behind one pointer
struct Place {
    std::string path; // `p`, `p.n`
    int pointers = 0;

    explicit Place(std::string_view name) {
        while (!name.empty() && (name.front() == '*' || name.front() == '&')) {
            pointers += name.front() == '*' ? 1 : -1;
            name.remove_prefix(1);
        }
        path = name;
        for (std::size_t pos; (pos = path.find("->")) != std::string::npos; ++pointers)
            path.replace(pos, 2, ".");
        pointers += static_cast<int>(std::ranges::count(path, '['));
    }
    bool isElement() const { return path.find_first_of("[(") != std::string::npos; }

    // whether changing this changes `other`: it is the same, or a member or an element of this
    bool contains(Place const &other) const {
        return pointers <= other.pointers && other.path.starts_with(path) &&
               (other.path.size() == path.size() || !isAsciiIdentifierContinue(other.path[path.size()]));
    }
};

class Search {
  public:
    Search(Symbol const &size, VarDecl const *variable, Symbols &symbols)
        : isNumber_(size.withoutLogarithm().kind() == SizeKind::plain), place_(size.name().text), variable_(variable),
          symbols_(symbols) {}

    // whether something in `s` may change the size
    bool isChangedIn(Stmt const *s) {
        if (!s)
            return false;
        if (auto const *lambda = dyn_cast<LambdaExpr>(s)) // capturing a variable is not a use of it
            return isChangedIn(lambda->getBody()) ||
                   std::ranges::any_of(lambda->captures(), [&](LambdaCapture const &capture) {
                       auto const *init =
                           capture.capturesVariable() ? dyn_cast<VarDecl>(capture.getCapturedVar()) : nullptr;
                       return init && init->isInitCapture() && isChangedIn(init->getInit());
                   });
        auto const *e = dyn_cast<Expr>(s);
        if (!e)
            return isChangedInside(s);
        if (auto const *bin = dyn_cast<BinaryOperator>(e)) {
            if (bin->isAssignmentOp() && isPath(bin->getLHS()))
                return isAssigned(bin->getLHS(), bin->getOpcode() == BO_Assign) || isChangedIn(bin->getRHS());
            if (bin->isComparisonOp()) // does not do anything with a pointer either
                return isChangedByComparing(bin->getLHS()) || isChangedByComparing(bin->getRHS());
        }
        if (auto const *unary = dyn_cast<UnaryOperator>(e);
            unary && unary->isIncrementDecrementOp() && isPath(unary->getSubExpr()))
            return isAssigned(unary->getSubExpr(), false);
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(e); op && op->getNumArgs() > 0 && isPath(op->getArg(0))) {
            bool const isStep = op->getOperator() == OO_PlusPlus || op->getOperator() == OO_MinusMinus;
            if (isStep || op->isAssignmentOp())
                return isAssigned(op->getArg(0), op->getOperator() == OO_Equal) ||
                       (op->getNumArgs() > 1 && isChangedIn(op->getArg(1)));
        }
        if (auto const *call = dyn_cast<CXXMemberCallExpr>(e); call && !isPath(e))
            return isChangedIn(call->getCallee()) ||
                   std::ranges::any_of(std::views::iota(0U, call->getNumArgs()), [&](unsigned i) {
                       auto const *argument = call->getArg(i);
                       return isPath(argument) && makesElement(call->getMethodDecl(), i) ? isChangedOnTheWay(argument)
                                                                                         : isChangedIn(argument);
                   });
        if (!isPath(e))
            return isChangedInside(e);
        return (isWritable(e) && isHandedOver(e)) || isChangedOnTheWay(e);
    }

  private:
    bool isNumber_; // or else the size of a container
    Place place_;
    VarDecl const *variable_;
    Symbols &symbols_;

    bool isPath(Expr const *e) const { return rootVariable(e) == variable_; }

    bool isChangedInside(Stmt const *s) {
        return std::ranges::any_of(s->children(), [&](Stmt const *child) { return isChangedIn(child); });
    }

    bool isChangedByComparing(Expr const *e) { return isPath(e) ? isChangedOnTheWay(e) : isChangedIn(e); }

    // Whether what `e` is used for may write to it: not if its value is read, or if it is only visible as a constant.
    static bool isWritable(Expr const *e) {
        if (auto const *cast = dyn_cast<ImplicitCastExpr>(e);
            cast && (cast->getCastKind() == CK_PointerToBoolean || cast->getCastKind() == CK_UserDefinedConversion))
            return false;
        QualType const type = e->getType();
        if (type->isDependentType()) // in a template, what happens to it may not be known: assume nothing special
            return false;
        if (type->isPointerType())
            return !type->getPointeeType().isConstQualified();
        return e->isGLValue() && !type.isConstQualified();
    }

    // `path` gets another value; if not `isReplaced`, one that depends on its old value
    bool isAssigned(Expr const *path, bool isReplaced) {
        Place const changed{symbols_.name(path).text};
        // An iterator that moves stays in its container. A container that is changed is still known by the same name
        // for the caller, unless it is a copy.
        bool const isCaller = variable_->getType()->isReferenceType() || changed.pointers > 0;
        if (isNumber_ || (isReplaced && !isCaller && !changed.isElement()))
            if (changed.contains(place_))
                return true;
        return isChangedOnTheWay(path);
    }

    // a reference or pointer to `path` goes to something that may change it
    bool isHandedOver(Expr const *path) {
        if (!isNumber_)
            return false;
        Place changed{symbols_.name(path).text};
        if (path->getType()->isPointerType())
            ++changed.pointers; // only what it points to
        return changed.contains(place_);
    }

    // whether something is changed in selecting `path` from its variable: by an index or a member function
    bool isChangedOnTheWay(Expr const *path) {
        for (Expr const *e = path; e;) {
            e = e->IgnoreImplicit()->IgnoreParenCasts();
            Expr const *from = selectedFrom(e);
            if (auto const *call = dyn_cast<CallExpr>(e)) {
                if (from && !onlySelects(call) && isHandedOver(from->IgnoreImplicit()))
                    return true;
                for (auto const *argument : call->arguments())
                    if (argument != from && isChangedIn(argument))
                        return true;
            } else if (auto const *subscript = dyn_cast<ArraySubscriptExpr>(e)) {
                if (isChangedIn(subscript->getIdx()))
                    return true;
            }
            e = from;
        }
        return false;
    }

    // whether argument `i` of a member function of a standard container is only forwarded to construct an element, as
    // in `threads.emplace_back(job, n)`
    static bool makesElement(CXXMethodDecl const *method, unsigned i) {
        auto const *pattern =
            method && method->getParent()->isInStdNamespace() ? method->getTemplateInstantiationPattern() : nullptr;
        if (!pattern || pattern->getNumParams() == 0)
            return false;
        QualType type = pattern->getParamDecl(std::min(i, pattern->getNumParams() - 1))->getType();
        if (auto const *pack = type->getAs<PackExpansionType>())
            type = pack->getPattern();
        return type->isRValueReferenceType();
    }

    // whether calling this member function does not change its object, although the result may give access to it
    static bool onlySelects(CallExpr const *call) {
        auto const *method = dyn_cast_or_null<CXXMethodDecl>(call->getDirectCallee());
        if (!method || method->isConst() || method->isStatic())
            return true;
        switch (method->getOverloadedOperator()) {
        case OO_Subscript:
        case OO_Arrow:
        case OO_Star:
            return true;
        default:
            break;
        }
        static constexpr std::string_view selectors[] = {"begin", "end", "data", "at", "front", "back", "get", "value"};
        return method->getIdentifier() && std::ranges::contains(selectors, std::string_view{method->getName()});
    }
};

} // namespace

// Whether `size`, which depends on `variable`, may differ in `body`, the body of the function of the variable, from
// what it is at the start of it. A container that gets other contents counts as the same one, unless it is a copy or a
// pointer that is assigned to: sizes are named after a container whatever happens to it.
export bool mayChange(Symbol const &size, VarDecl const *variable, Stmt const *body, Symbols &symbols) {
    return Search{size, variable, symbols}.isChangedIn(body);
}

} // namespace csa
