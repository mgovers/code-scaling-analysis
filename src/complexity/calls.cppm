// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What calls cost: callee resolution, standard algorithms and argument substitution.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/Type.h"
#include "clang/Basic/SourceManager.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

export module csa.calls;

import csa.polynomial;
import csa.symbols;
import csa.loops;

using namespace clang;

namespace csa {

// the overriders (with a body) of each virtual method, by the canonical declaration of the overridden method
export using Overriders = std::map<CXXMethodDecl const *, std::vector<CXXMethodDecl const *>>;

// The recursion a call takes part in: what its arguments and callee cost. Implemented by csa.cost, which imports this
// module.
export class CostModel {
  public:
    virtual Poly cost(Stmt const *s) = 0;
    virtual Poly functionCost(FunctionDecl const *fd) = 0;

  protected:
    ~CostModel() = default;
};

export Stmt const *definitionBody(FunctionDecl const *fd) {
    FunctionDecl const *def = nullptr;
    if (fd->hasBody(def))
        return def->getBody();
    if (auto const *pattern = fd->getTemplateInstantiationPattern(); pattern && pattern->hasBody(def))
        return def->getBody();
    return nullptr;
}

namespace {

// standard algorithms / range adaptors that are linear in (the size of) their range argument
const std::set<std::string> linearCalls = {
    "transform",   "accumulate",  "reduce", "for_each",      "copy",        "copy_if",   "fill",
    "find",        "find_if",     "count",  "count_if",      "any_of",      "all_of",    "none_of",
    "equal",       "to",          "filter", "reverse",       "remove",      "remove_if", "replace",
    "min_element", "max_element", "iota",   "inner_product", "partial_sum",
};
const std::set<std::string> nlognCalls = {"sort", "stable_sort", "partial_sort", "nth_element"};

// name of the called function, also when the call is unresolved because of errors
std::string calleeName(Expr const *call) {
    if (auto const *c = dyn_cast<CallExpr>(call))
        if (auto const *fd = c->getDirectCallee())
            return fd->getNameAsString();
    Expr const *callee = nullptr;
    if (auto const *c = dyn_cast<CallExpr>(call))
        callee = c->getCallee();
    else if (auto const *r = dyn_cast<RecoveryExpr>(call); r && !r->subExpressions().empty())
        callee = r->subExpressions().front();
    if (!callee)
        return {};
    callee = callee->IgnoreParenImpCasts();
    if (auto const *u = dyn_cast<UnresolvedLookupExpr>(callee))
        return u->getName().getAsString();
    if (auto const *d = dyn_cast<DeclRefExpr>(callee))
        return d->getNameInfo().getAsString();
    if (auto const *d = dyn_cast<DependentScopeDeclRefExpr>(callee))
        return d->getDeclName().getAsString();
    if (auto const *m = dyn_cast<MemberExpr>(callee))
        return m->getMemberNameInfo().getAsString();
    if (auto const *m = dyn_cast<CXXDependentScopeMemberExpr>(callee))
        return m->getMember().getAsString();
    if (auto const *m = dyn_cast<UnresolvedMemberExpr>(callee))
        return m->getMemberName().getAsString();
    return {};
}

bool arityFits(FunctionDecl const *fd, std::size_t nargs) {
    return nargs <= fd->getNumParams() && nargs >= fd->getMinRequiredArguments();
}

// the candidate with a body that accepts `nargs` arguments, if there is exactly one: without overload resolution
// an ambiguous pick could be a different function (and even look like recursion)
FunctionDecl const *pickOverload(auto const &candidates, std::size_t nargs) {
    FunctionDecl const *picked = nullptr;
    for (NamedDecl const *nd : candidates) {
        if (auto const *ftd = dyn_cast<FunctionTemplateDecl>(nd))
            nd = ftd->getTemplatedDecl();
        auto const *fd = dyn_cast<FunctionDecl>(nd);
        if (!fd || !arityFits(fd, nargs) || !definitionBody(fd))
            continue;
        if (picked && picked->getCanonicalDecl() != fd->getCanonicalDecl())
            return nullptr;
        picked = fd;
    }
    return picked;
}

CXXRecordDecl const *recordOf(QualType type) {
    type = type.getCanonicalType();
    if (type->isPointerType())
        type = type->getPointeeType().getCanonicalType();
    if (auto const *tst = type->getAs<TemplateSpecializationType>())
        if (auto const *td = tst->getTemplateName().getAsTemplateDecl())
            if (auto const *ctd = dyn_cast<ClassTemplateDecl>(td))
                return ctd->getTemplatedDecl();
    return type->getAsCXXRecordDecl();
}

// The function being called, also when the call is dependent (inside a template): members of a dependent object
// whose type is a known class template, and unqualified calls with unresolved overloads.
FunctionDecl const *resolveCallee(Expr const *call) {
    auto const *ce = dyn_cast<CallExpr>(call);
    if (!ce)
        return nullptr;
    if (auto const *fd = ce->getDirectCallee())
        return fd;
    std::size_t nargs = ce->getNumArgs();
    Expr const *callee = ce->getCallee()->IgnoreParenImpCasts();
    if (auto const *u = dyn_cast<UnresolvedLookupExpr>(callee))
        return pickOverload(u->decls(), nargs);
    CXXRecordDecl const *record = nullptr;
    DeclarationName member;
    if (auto const *m = dyn_cast<CXXDependentScopeMemberExpr>(callee)) {
        if (!m->isImplicitAccess())
            record = recordOf(m->getBaseType());
        member = m->getMember();
    } else if (auto const *m = dyn_cast<UnresolvedMemberExpr>(callee)) {
        if (!m->isImplicitAccess())
            record = recordOf(m->getBaseType());
        member = m->getMemberName();
    }
    if (!record || !record->hasDefinition())
        return nullptr;
    return pickOverload(record->lookup(member), nargs);
}

// A resolved call to a function outside namespace std (and its nested namespaces) that merely shares the name of a
// standard algorithm, e.g. Boost's `iterator_core_access::equal`: not a linear algorithm. Unresolved calls (in
// code with errors or in templates) still go by name.
bool isNonStandard(Expr const *call) {
    FunctionDecl const *fd = resolveCallee(call);
    if (!fd)
        return false;
    for (DeclContext const *dc = fd->getDeclContext(); dc; dc = dc->getParent())
        if (dc->isStdNamespace())
            return false;
    return true;
}

} // namespace

export class CallAnalyzer {
  public:
    CallAnalyzer(ASTContext const &ctx, SymbolPrinter const &symbols, LoopNest const &loops, Overriders overriders,
                 CostModel &model)
        : ctx_(ctx), symbols_(symbols), loops_(loops), overriders_(std::move(overriders)), model_(model) {}

    // The cost of `s` if it is a call, including its arguments and the function it calls. This is the only place that
    // decides what counts as a call: anything else that runs a function (such as a constructor) belongs here too.
    std::optional<Poly> tryCost(Stmt const *s) {
        // a RecoveryExpr is a call that is unresolved because of errors, if it names a callee
        if (auto const *e = dyn_cast<Expr>(s);
            e && (isa<CallExpr>(e) || (isa<RecoveryExpr>(e) && !calleeName(e).empty())))
            return callCost(e, nullptr);
        return std::nullopt;
    }

  private:
    ASTContext const &ctx_;
    SymbolPrinter const &symbols_;
    LoopNest const &loops_;
    Overriders overriders_;
    CostModel &model_;

    static std::vector<Expr const *> arguments(Expr const *call) {
        if (auto const *ce = dyn_cast<CallExpr>(call))
            return {ce->arg_begin(), ce->arg_end()};
        return {};
    }

    static CXXOperatorCallExpr const *asPipe(Expr const *e) {
        auto const *op = dyn_cast<CXXOperatorCallExpr>(e->IgnoreParenImpCasts());
        return op && op->getOperator() == OO_Pipe && op->getNumArgs() == 2 ? op : nullptr;
    }

    // whether `call` is a standard algorithm or range adaptor with a cost of its own
    static bool isAlgorithm(Expr const *call) {
        std::string const name = calleeName(call);
        return (linearCalls.contains(name) || nlognCalls.contains(name)) && !isNonStandard(call);
    }

    // `piped`: the range on the left of the `|` that `call` is the right-hand side of, if any
    Poly callCost(Expr const *call, Expr const *piped) {
        if (auto const *pipe = asPipe(call))
            return pipeCost(pipe, piped);
        Poly argCost;
        for (auto const *a : arguments(call))
            argCost += model_.cost(a);
        return argCost + (isAlgorithm(call) ? algorithmCost(call, piped) : functionCallCost(call));
    }

    // `range | adaptor(...)`: the adaptor works on the range on the left. Each operand is costed exactly once.
    Poly pipeCost(CXXOperatorCallExpr const *pipe, Expr const *piped) {
        Expr const *lhs = pipe->getArg(0);
        return Poly::constant(1) + pipedCost(lhs, piped) + pipedCost(pipe->getArg(1), lhs);
    }

    // the cost of an operand of `|` that receives the range `piped`
    Poly pipedCost(Expr const *operand, Expr const *piped) {
        Expr const *e = operand->IgnoreParenImpCasts();
        if (piped && (asPipe(e) || isAlgorithm(e)))
            return callCost(e, piped);
        return model_.cost(operand);
    }

    Poly algorithmCost(Expr const *call, Expr const *piped) {
        std::string range = piped ? symbols_.print(piped) : "";
        for (auto const *a : arguments(call)) {
            if (!range.empty())
                break;
            if (!isa<LambdaExpr>(a->IgnoreParenImpCasts()))
                range = rangeName(a);
        }
        if (range.empty())
            range = "range";
        Poly n = Poly::symbol("count(" + range + ")");
        Poly perElement = Poly::constant(1);
        for (auto const *a : arguments(call))
            if (auto const *l = dyn_cast<LambdaExpr>(a->IgnoreParenImpCasts()))
                perElement += model_.cost(l->getBody());
        Poly c = n * perElement;
        if (nlognCalls.contains(calleeName(call)))
            c = c * Poly::symbol("log(count(" + range + "))");
        return c;
    }

    // a call to a function that is not an algorithm: constant, plus what the function costs if its body is known
    Poly functionCallCost(Expr const *call) {
        Poly c = Poly::constant(1);
        FunctionDecl const *fd = resolveCallee(call);
        if (fd && !ctx_.getSourceManager().isInSystemHeader(fd->getLocation())) {
            c += substituteArguments(model_.functionCost(fd), fd, cast<CallExpr>(call));
            // a virtual call may reach any overrider: add them all (an upper bound; usually there is one)
            if (auto const *method = dyn_cast<CXXMethodDecl>(fd); method && method->isVirtual())
                if (auto it = overriders_.find(method->getCanonicalDecl()); it != overriders_.end())
                    for (auto const *overrider : it->second)
                        c += substituteArguments(model_.functionCost(overrider), overrider, cast<CallExpr>(call));
        }
        return c;
    }

    // express the cost of `callee` in terms of the arguments of this call
    Poly substituteArguments(Poly const &calleeCost, FunctionDecl const *callee, CallExpr const *call) const {
        FunctionDecl const *def = nullptr;
        callee->hasBody(def) ||
            (callee->getTemplateInstantiationPattern() && callee->getTemplateInstantiationPattern()->hasBody(def));
        if (!def)
            return calleeCost;
        std::map<std::string, Poly> mapping;
        auto const *method = dyn_cast<CXXMethodDecl>(def);
        unsigned const offset =
            isa<CXXOperatorCallExpr>(call) && method && method->isImplicitObjectMemberFunction() ? 1 : 0;
        unsigned n = std::min<unsigned>(def->getNumParams(), call->getNumArgs() - offset);
        for (unsigned i = 0; i < n; ++i) {
            std::string param = def->getParamDecl(i)->getNameAsString();
            if (param.empty())
                continue;
            Expr const *arg = call->getArg(i + offset)->IgnoreParenImpCasts();
            if (auto total = loops_.partitionTotal(arg)) {
                mapping[param] = mapping["count(" + param + ")"] = Poly::symbol(*total);
                continue;
            }
            if (arg->isValueDependent() || !arg->getIntegerConstantExpr(ctx_)) {
                std::string text = symbols_.print(arg);
                mapping[param] = Poly::symbol(text);
                mapping["count(" + param + ")"] = Poly::symbol("count(" + text + ")");
                mapping["total(" + param + ")"] = Poly::symbol("total(" + text + ")");
            } else {
                mapping[param] = Poly::constant(std::max<long>(arg->getIntegerConstantExpr(ctx_)->getSExtValue(), 1));
            }
        }
        return calleeCost.substitute(mapping);
    }

    // The container behind a range argument. For iterator arguments (`first = v.begin() + 2`, `v.end()`,
    // `std::begin(v)`) that is `v`: look through local iterator variables, offsets and begin()/end()/data().
    std::string rangeName(Expr const *e) const {
        for (int depth = 0; depth < 8; ++depth) {
            e = e->IgnoreImplicit()->IgnoreParenImpCasts();
            if (auto const *construct = dyn_cast<CXXConstructExpr>(e); construct && construct->getNumArgs() == 1) {
                e = construct->getArg(0); // copy of an iterator
            } else if (auto const *ref = dyn_cast<DeclRefExpr>(e)) {
                auto const *var = dyn_cast<VarDecl>(ref->getDecl());
                if (!var || isa<ParmVarDecl>(var) || !var->hasInit())
                    break;
                e = var->getInit();
            } else if (auto const *bin = dyn_cast<BinaryOperator>(e);
                       bin && (bin->getOpcode() == BO_Add || bin->getOpcode() == BO_Sub)) {
                e = bin->getLHS();
            } else if (auto const *op = dyn_cast<CXXOperatorCallExpr>(e);
                       op && (op->getOperator() == OO_Plus || op->getOperator() == OO_Minus)) {
                e = op->getArg(0);
            } else if (auto const *member = dyn_cast<CXXMemberCallExpr>(e);
                       member && member->getImplicitObjectArgument() &&
                       std::set<std::string>{"begin", "end", "cbegin", "cend", "data"}.contains(
                           member->getMethodDecl()->getNameAsString())) {
                e = member->getImplicitObjectArgument();
            } else if (auto const *call = dyn_cast<CallExpr>(e);
                       call && call->getNumArgs() == 1 && call->getDirectCallee() &&
                       std::set<std::string>{"begin", "end", "cbegin", "cend", "data"}.contains(
                           call->getDirectCallee()->getNameAsString())) {
                e = call->getArg(0);
            } else {
                break;
            }
        }
        return symbols_.print(e);
    }
};

} // namespace csa
