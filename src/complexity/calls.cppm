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
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

export module csa.calls;

import csa.polynomial;
import csa.symbols;
import csa.changes;
import csa.ranges;
import csa.loops;
import csa.summary;

using namespace clang;

namespace csa {

// the overriders (with a body) of each virtual method, by the canonical declaration of the overridden method
export using Overriders = std::map<CXXMethodDecl const *, std::vector<CXXMethodDecl const *>>;

// The recursion a call takes part in: what its arguments and callee cost. Implemented by csa.cost, which imports this
// module.
export class CostEvaluator {
  public:
    virtual Poly cost(Stmt const *s) = 0;
    // all iterations of `loop`, which each evaluate `parts`
    virtual Poly repeated(Loop const &loop, std::vector<Stmt const *> const &parts) = 0;
    virtual FunctionSummary const &summary(FunctionDecl const *fd) = 0;
    // the function whose body is being analyzed
    virtual FunctionDecl const *currentFunction() const = 0;

  protected:
    ~CostEvaluator() = default;
};

// The declaration of `fd` that has its body (for an instantiation without one: that of the template), or null. The
// parameters that the body uses are those of this declaration.
export FunctionDecl const *definition(FunctionDecl const *fd) {
    FunctionDecl const *def = nullptr;
    if (fd->hasBody(def))
        return def;
    if (auto const *pattern = fd->getTemplateInstantiationPattern(); pattern && pattern->hasBody(def))
        return def;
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
        if (!fd || !arityFits(fd, nargs) || !definition(fd))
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
    CallAnalyzer(ASTContext const &ctx, Symbols &symbols, LoopNest &loops, Overriders overriders,
                 CostEvaluator &evaluator)
        : ctx_(ctx), symbols_(symbols), loops_(loops), overriders_(std::move(overriders)), evaluator_(evaluator) {}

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
    Symbols &symbols_;
    LoopNest &loops_;
    Overriders overriders_;
    CostEvaluator &evaluator_;
    std::map<VarDecl const *, Expr const *> fixedValues_; // see csa::fixedValue
    std::map<Symbol, bool> changes_;                      // see isChanged

    static std::vector<Expr const *> arguments(Expr const *call) {
        if (auto const *ce = dyn_cast<CallExpr>(call))
            return {ce->arg_begin(), ce->arg_end()};
        return {};
    }

    // `v` in `v.f()`, or null if `call` is not to a member function; the current object if there is none before the
    // name
    static Expr const *objectOf(Expr const *call) {
        auto const *ce = dyn_cast<CallExpr>(call);
        if (!ce)
            return nullptr;
        Expr const *callee = ce->getCallee()->IgnoreParenImpCasts();
        return isa<MemberExpr, CXXDependentScopeMemberExpr, UnresolvedMemberExpr>(callee) ? selectedFrom(callee)
                                                                                          : nullptr;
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
            argCost += evaluator_.cost(a);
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
        return evaluator_.cost(operand);
    }

    // an algorithm is a loop over its range, with the bodies of the lambdas that are passed to it inside
    Poly algorithmCost(Expr const *call, Expr const *piped) {
        // or else the object of a member function (`text.find(c)`), or the first argument that is not a lambda
        Expr const *walked = piped ? piped : objectOf(call);
        std::vector<Stmt const *> bodies;
        ParmVarDecl const *element = nullptr;
        for (auto const *a : arguments(call)) {
            auto const *lambda = dyn_cast<LambdaExpr>(a->IgnoreParenImpCasts());
            if (!lambda) {
                if (!walked)
                    walked = a;
                continue;
            }
            bodies.push_back(lambda->getBody());
            // with more parameters it is not known which of them is the element, or how often it is passed
            if (auto const *op = lambda->getCallOperator(); !element && op->getNumParams() == 1)
                element = op->getParamDecl(0);
        }
        if (!walked) // no argument tells which range it is
            return evaluator_.repeated(loops_.describeAlgorithm(call), bodies);
        Range const range = describeRange(walked);
        if (!nlognCalls.contains(calleeName(call)))
            return evaluator_.repeated(loops_.describeAlgorithm(call, range, Poly::constant(1), element), bodies);
        Poly const comparisons = logarithm(loops_.sizeOf(range, LoopNest::PartRule::element).value);
        return evaluator_.repeated(loops_.describeAlgorithm(call, range, comparisons, nullptr), bodies);
    }

    // a call to a function that is not an algorithm: constant, plus what the function costs if its body is known
    Poly functionCallCost(Expr const *call) {
        Poly c = Poly::constant(1);
        FunctionDecl const *fd = resolveCallee(call);
        if (fd && !ctx_.getSourceManager().isInSystemHeader(fd->getLocation())) {
            c += costFor(fd, cast<CallExpr>(call));
            // a virtual call may reach any overrider: add them all (an upper bound; usually there is one)
            if (auto const *method = dyn_cast<CXXMethodDecl>(fd); method && method->isVirtual())
                if (auto it = overriders_.find(method->getCanonicalDecl()); it != overriders_.end())
                    for (auto const *overrider : it->second)
                        c += costFor(overrider, cast<CallExpr>(call));
        }
        return c;
    }

    // The cost of `callee` in terms of the arguments of this call. Its other variables mean nothing here: they get the
    // name of the function in front.
    Poly costFor(FunctionDecl const *callee, CallExpr const *call) {
        FunctionSummary const &summary = evaluator_.summary(callee);
        FunctionDecl const *def = definition(callee);
        if (!def)
            return summary.cost;
        Arguments arguments;
        bindArguments(arguments, summary, def, call);
        bindClosures(arguments, call);
        return inCallerTerms(summary.cost, def, arguments);
    }

    // By parameter. There can be more than one for the parameters of a function that made several closures.
    using Arguments = std::map<VariableId, std::vector<Expr const *>>;

    Poly inCallerTerms(Poly const &cost, FunctionDecl const *callee, Arguments const &arguments, int depth = 0) {
        return cost.substitute([&](Symbol const &s) -> std::optional<Poly> {
            Symbol const size = loops_.closeOverCaller(s);
            if (!size.variable())
                return Poly::symbol(size);
            auto const *variable = symbols_.declaration(*size.variable());
            auto const *function = owner(variable);
            if (size.name().length > 0) {
                if (auto it = arguments.find(*size.variable()); it != arguments.end() && !isChanged(size, variable))
                    if (auto value = argumentsSize(size, it->second))
                        return value;
                if (function && isWithin(function, callee) && depth < 8)
                    if (auto const value = derivedSize(size, variable, callee))
                        return inCallerTerms(*value, callee, arguments, depth + 1);
            }
            // a lambda in an argument of an algorithm is analyzed as a part of the current function
            auto const *reader = evaluator_.currentFunction();
            if (function && function != callee && isWithin(function, reader) && !isWithin(reader, function))
                return Poly::symbol(size);
            return Poly::symbol(size.withName(symbols_.visibleFrom(reader, size.name())));
        });
    }

    // whether `size`, which depends on `variable`, may differ from its first value when the function uses it
    bool isChanged(Symbol const &size, ValueDecl const *variable) {
        auto const [it, isNew] = changes_.try_emplace(size, false);
        if (isNew)
            if (auto const *def = definition(owner(variable)))
                it->second = mayChange(size, variable, def->getBody());
        return it->second;
    }

    // `size`, which depends on the local variable `variable` of `callee`, in terms of what the variable was computed
    // from; nothing if that is not known, or not something that has a meaning outside of `callee`
    std::optional<Poly> derivedSize(Symbol const &size, ValueDecl const *variable, FunctionDecl const *callee) {
        if (size.isLog()) {
            auto const value = derivedSize(size.withoutLogarithm(), variable, callee);
            return value ? std::optional(logarithm(*value)) : std::nullopt;
        }
        if (auto const *element = symbols_.elementName(*size.variable()); element && !isChanged(size, variable))
            return Poly::symbol(size.withName(size.name().withRoot(*element)));
        auto const *var = dyn_cast<VarDecl>(variable);
        if (!var)
            return std::nullopt;
        auto [it, isNew] = fixedValues_.try_emplace(var, nullptr);
        if (isNew)
            it->second = fixedValue(var, callee->getBody(), symbols_);
        Expr const *value = it->second;
        if (!value)
            return std::nullopt;
        if (size.kind() != SizeKind::plain || !size.name().isJustVariable()) {
            if (!isSelection(value))
                return std::nullopt;
            return Poly::symbol(size.withName(size.name().withRoot(symbols_.name(value))));
        }
        bool known = true;
        Poly const result = sizeOfValue(value, ctx_, [&](Range const &range) {
            known = known && isSelection(range.what);
            return Poly::symbol(Symbol{range.kind, symbols_.name(range.what)});
        });
        return known ? std::optional(result) : std::nullopt;
    }

    static void bindArguments(Arguments &arguments, FunctionSummary const &summary, FunctionDecl const *def,
                              CallExpr const *call) {
        auto const *method = dyn_cast<CXXMethodDecl>(def);
        unsigned const offset =
            isa<CXXOperatorCallExpr>(call) && method && method->isImplicitObjectMemberFunction() ? 1 : 0;
        for (unsigned i = 0; i < summary.params.size() && i + offset < call->getNumArgs(); ++i)
            if (summary.params[i])
                arguments[*summary.params[i]].push_back(call->getArg(i + offset));
    }

    // A closure that is called or passed on here, but was made by another function (`make(values)(n)`, or
    // `auto job = make(values); job(n)`), refers to the parameters of that function: bind those too.
    void bindClosures(Arguments &arguments, CallExpr const *call) {
        for (auto const *arg : call->arguments()) {
            Expr const *e = withoutCopies(arg);
            if (auto const *ref = dyn_cast<DeclRefExpr>(e))
                if (auto const *var = dyn_cast<VarDecl>(ref->getDecl());
                    var && !isa<ParmVarDecl>(var) && var->hasInit())
                    e = withoutCopies(var->getInit());
            auto const *maker = dyn_cast<CallExpr>(e);
            auto const *record = maker ? maker->getType()->getAsCXXRecordDecl() : nullptr;
            if (!record || !record->isLambda() || !maker->getDirectCallee())
                continue;
            if (auto const *def = definition(maker->getDirectCallee()))
                bindArguments(arguments, evaluator_.summary(def), def, maker);
        }
    }

    // `size`, which depends on a parameter, for any of `args`: it is not known which of them it is about, so at most
    // the sum of all that differ
    std::optional<Poly> argumentsSize(Symbol const &size, std::vector<Expr const *> const &args) {
        std::vector<Poly> values;
        for (auto const *arg : args) {
            auto value = argumentSize(size, arg);
            if (!value)
                return std::nullopt;
            if (!std::ranges::contains(values, value->terms, &Poly::terms))
                values.push_back(*std::move(value));
        }
        return std::ranges::fold_left(values, Poly{}, std::plus{});
    }

    // `size`, which depends on a parameter, for the argument `arg`; nothing if the argument has no name
    std::optional<Poly> argumentSize(Symbol const &size, Expr const *arg) {
        if (size.isLog()) {
            auto const value = argumentSize(size.withoutLogarithm(), arg);
            return value ? std::optional(logarithm(*value)) : std::nullopt;
        }
        if (auto const *byDefault = dyn_cast<CXXDefaultArgExpr>(arg))
            arg = byDefault->getExpr();
        bool const isParameter = size.name().isJustVariable();
        auto const sizeOf = [&](Range const &range) { return loops_.sizeOf(range, LoopNest::PartRule::element); };
        if (isParameter && size.kind() == SizeKind::plain)
            return sizeOfValue(arg, ctx_, [&](Range const &range) { return sizeOf(range).value; });

        Range const range = describeRange(arg);
        Name const argument = symbols_.name(range.what);
        if (argument.text.empty())
            return std::nullopt;
        if (isParameter && size.kind() == SizeKind::count)
            return sizeOf(range).value;
        Name name = size.name().withRoot(argument);
        auto const part = sizeOf(range).partitionOf;
        if (part && (size.kind() == SizeKind::plain || size.kind() == SizeKind::count)) // of something in the element
            return Poly::symbol(Symbol{SizeKind::part, std::move(name), part});
        if (part && size.kind() == SizeKind::total && !size.openOver()) // all of this part: summed over the parts
            return Poly::symbol(Symbol{SizeKind::total, std::move(name), part});
        return Poly::symbol(size.withName(std::move(name)));
    }
};

} // namespace csa
