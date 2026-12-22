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
// the same, but as free functions only: a member function of that name (`list.unique()`, `m.rotate(angle)`) is
// something else
const std::set<std::string> linearFreeCalls = {
    "adjacent_difference",
    "adjacent_find",
    "contains",
    "copy_backward",
    "destroy",
    "erase",
    "erase_if",
    "exclusive_scan",
    "find_if_not",
    "find_last",
    "find_last_if",
    "find_last_if_not",
    "fold_left",
    "fold_left_first",
    "fold_right",
    "fold_right_last",
    "generate",
    "inclusive_scan",
    "inplace_merge",
    "is_heap",
    "is_heap_until",
    "is_partitioned",
    "is_sorted",
    "is_sorted_until",
    "lexicographical_compare",
    "make_heap",
    "minmax_element",
    "mismatch",
    "move_backward",
    "next_permutation",
    "partition",
    "partition_copy",
    "prev_permutation",
    "remove_copy",
    "remove_copy_if",
    "replace_copy",
    "replace_copy_if",
    "replace_if",
    "reverse_copy",
    "rotate",
    "rotate_copy",
    "sample",
    "shift_left",
    "shift_right",
    "shuffle",
    "stable_partition",
    "swap_ranges",
    "transform_exclusive_scan",
    "transform_inclusive_scan",
    "transform_reduce",
    "uninitialized_copy",
    "uninitialized_fill",
    "uninitialized_move",
    "unique",
    "unique_copy",
};
// these are only linear if they are given a range: `min(v)`, but not `min(a, b)` or `min({a, b})`
const std::set<std::string> linearRangeCalls = {"min", "max", "minmax"};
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
    struct TypeOrder {
        bool operator()(QualType a, QualType b) const { return a.getAsOpaquePtr() < b.getAsOpaquePtr(); }
    };

    ASTContext const &ctx_;
    Symbols &symbols_;
    LoopNest &loops_;
    Overriders overriders_;
    CostEvaluator &evaluator_;
    std::map<VarDecl const *, Expr const *> fixedValues_;                  // see csa::fixedValue
    std::map<QualType, std::set<FunctionDecl const *>, TypeOrder> makers_; // see makersIn
    std::map<Symbol, bool> changes_;                                       // see isChanged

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
        bool const isLinear = linearCalls.contains(name) || (linearFreeCalls.contains(name) && !objectOf(call)) ||
                              (linearRangeCalls.contains(name) && !objectOf(call) && takesRange(call)) ||
                              (name == "move" && !objectOf(call) && arguments(call).size() > 1);
        return (isLinear || nlognCalls.contains(name)) && !isNonStandard(call);
    }

    // whether `call`, to a function that takes either values or a range of them, is given a range
    static bool takesRange(Expr const *call) {
        auto args = arguments(call);
        std::erase_if(args, [](Expr const *arg) { return isa<CXXDefaultArgExpr>(arg); });
        if (args.empty() || (args.size() > 1 && !isa<LambdaExpr, InitListExpr>(args[1]->IgnoreParenImpCasts())))
            return false;
        return !isa<InitListExpr, CXXStdInitializerListExpr>(withoutCopies(args[0]));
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
        Bindings bindings;
        bindArguments(bindings.arguments, summary, def, call);
        bindClosures(bindings, call);
        return inCallerTerms(summary.cost, def, bindings);
    }

    // By parameter. There can be more than one for the parameters of a function that made several closures.
    using Arguments = std::map<VariableId, std::vector<Expr const *>>;

    struct Bindings {
        Arguments arguments;
        std::set<FunctionDecl const *> open; // the functions whose variables a later caller may know, see bindClosures
        // what is known already: see derivedSize, and that in terms of the caller, by how many others it is used
        // through
        std::map<std::pair<Symbol, bool>, std::optional<Poly>> values = {};
        std::map<std::pair<std::pair<Symbol, bool>, int>, std::optional<Poly>> derived = {};
    };

    Poly inCallerTerms(Poly const &cost, FunctionDecl const *callee, Bindings &bindings, int depth = 0) {
        int const degree = degreeInLocals(cost, bindings);
        return cost.substitute([&](Symbol const &s) -> std::optional<Poly> {
            Symbol const size = loops_.closeOverCaller(s);
            if (!size.variable())
                return Poly::symbol(size);
            auto const *variable = symbols_.declaration(*size.variable());
            auto const *function = owner(variable);
            if (size.name().length > 0) {
                auto const it = bindings.arguments.find(*size.variable());
                if (it != bindings.arguments.end() && !isChanged(size, variable))
                    if (auto value = argumentsSize(size, it->second))
                        return value;
                if (function && isWithin(function, callee) && depth < 8) {
                    std::pair const key{size, loops_.signs().isNegated(variable)};
                    auto const [known, isNew] = bindings.derived.try_emplace({key, depth});
                    if (isNew) {
                        auto value = bindings.values.find(key);
                        if (value == bindings.values.end())
                            value = bindings.values.emplace(key, derivedSize(size, variable, callee)).first;
                        if (value->second)
                            known->second = inCallerTerms(*value->second, callee, bindings, depth + 1);
                    }
                    if (known->second && known->second->isSmall(degree))
                        return known->second;
                }
            }
            auto const *reader = evaluator_.currentFunction();
            bool const isAround = function && isWithin(reader, function);
            // a lambda in an argument of an algorithm is analyzed as a part of the current function
            bool const isInside = function && function != callee && isWithin(function, reader) && !isAround;
            Name name = isInside ? size.name() : symbols_.visibleFrom(reader, size.name());
            if (isInside || isAround)
                name.variable = symbols_.inThisCall(*name.variable);
            else if (function && !bindings.open.contains(function->getCanonicalDecl()))
                name.variable = symbols_.inUnknownCall(*name.variable); // later callers do not know its value either
            return Poly::symbol(size.withName(std::move(name)));
        });
    }

    // how many local variables are multiplied in `cost`, at most
    static int degreeInLocals(Poly const &cost, Bindings const &bindings) {
        int result = 1;
        for (auto const &[monomial, coefficient] : cost.terms) {
            int degree = 0;
            for (auto const &[size, exponent] : monomial)
                if (size.variable() && !bindings.arguments.contains(*size.variable()))
                    degree += exponent;
            result = std::max(result, degree);
        }
        return result;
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
        auto const *current = loops_.signs().setFunction(callee);
        Poly const result = sizeOfValue(
            value, ctx_,
            [&](Range const &range) {
                known = known && isSelection(range.what);
                return Poly::symbol(Symbol{range.kind, symbols_.name(range.what)});
            },
            loops_.signs(), loops_.signs().isNegated(variable));
        loops_.signs().setFunction(current);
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

    // Where the closures that a call can reach come from. Its cost refers to the variables of the functions that they
    // were made in, by function and not by closure.
    struct Closures {
        std::vector<std::pair<FunctionDecl const *, CallExpr const *>> made; // by this call to this function
        std::set<FunctionDecl const *> passed; // in one of these, and given to the current function by its caller
        std::set<FunctionDecl const *> unknown;
    };

    // A closure that is called or passed on here, but was made by another function (`make(values)(n)`, or
    // `auto job = make(values); job(n)`), refers to the parameters of that function: bind those too. That is only right
    // if it is known for all closures from that function what it was called with. If all of them are parameters of the
    // current function, its caller may know. Otherwise nobody does.
    void bindClosures(Bindings &bindings, CallExpr const *call) {
        Closures closures;
        for (auto const *arg : call->arguments())
            findClosures(closures, arg);
        for (auto const &[maker, unused] : closures.made)
            for (auto const *outer : functionsAround(maker))
                if (outer != maker->getCanonicalDecl())
                    closures.unknown.insert(outer);
        bindings.open = closures.passed;
        for (auto const *function : closures.unknown)
            bindings.open.erase(function);
        for (auto const &[maker, unused] : closures.made)
            bindings.open.erase(maker->getCanonicalDecl());
        for (auto const &[maker, made] : closures.made)
            if (auto const *function = maker->getCanonicalDecl();
                !closures.unknown.contains(function) && !closures.passed.contains(function))
                bindArguments(bindings.arguments, evaluator_.summary(maker), maker, made);
    }

    void findClosures(Closures &closures, Expr const *e, int depth = 0) {
        e = withoutCopies(e);
        while (auto const *moved = movedFrom(e))
            e = withoutCopies(moved);
        if (auto const *conditional = dyn_cast<ConditionalOperator>(e); conditional && depth < 8) {
            findClosures(closures, conditional->getTrueExpr(), depth + 1);
            findClosures(closures, conditional->getFalseExpr(), depth + 1);
            return;
        }
        if (auto const *ref = dyn_cast<DeclRefExpr>(e))
            if (auto const *var = dyn_cast<VarDecl>(ref->getDecl()); var && depth < 8)
                return findClosures(closures, var, depth + 1);
        auto const *type = e->getType()->getAsCXXRecordDecl();
        if (auto const *lambda = dyn_cast<LambdaExpr>(e); lambda && depth < 8) { // it can call what it captures
            for (auto const &capture : lambda->captures())
                if (auto const *var =
                        capture.capturesVariable() ? dyn_cast<VarDecl>(capture.getCapturedVar()) : nullptr)
                    findClosures(closures, var, depth + 1);
            return;
        }
        if (auto const *maker = dyn_cast<CallExpr>(e); maker && type && type->isLambda() && depth < 8)
            if (auto const *def = maker->getDirectCallee() ? definition(maker->getDirectCallee()) : nullptr)
                if (auto const *around = dyn_cast<FunctionDecl>(type->getDeclContext());
                    around && around->getCanonicalDecl() == def->getCanonicalDecl()) {
                    closures.made.emplace_back(def, maker);
                    for (auto const *arg : maker->arguments()) // it can call these
                        findClosures(closures, arg, depth + 1);
                    return;
                }
        closures.unknown.insert_range(makersIn(e->getType()));
    }

    void findClosures(Closures &closures, VarDecl const *var, int depth) {
        QualType const type = var->getType().getNonReferenceType();
        auto const *record = type->getAsCXXRecordDecl();
        bool const isClosure = record && record->isLambda(); // which cannot be assigned to, if it has captures
        auto const *function = owner(var);
        if (isClosure && isa<ParmVarDecl>(var) && function && isWithin(evaluator_.currentFunction(), function))
            closures.passed.insert_range(makersIn(type));
        else if (isClosure && !isa<ParmVarDecl>(var) && !var->isCXXForRangeDecl() && var->hasInit() && depth < 8)
            findClosures(closures, var->getInit(), depth);
        else
            closures.unknown.insert_range(makersIn(type));
        // what a `std::function` calls is not known, but at least what it starts with can be counted
        if (record && record->isInStdNamespace() && record->getName() == "function" && !isa<ParmVarDecl>(var) &&
            var->hasInit() && depth < 8)
            findClosures(closures, var->getInit(), depth);
    }

    static std::vector<FunctionDecl const *> functionsAround(Decl const *decl) {
        std::vector<FunctionDecl const *> functions;
        if (auto const *function = dyn_cast<FunctionDecl>(decl))
            functions.push_back(function->getCanonicalDecl());
        for (auto const *dc = decl->getDeclContext(); dc; dc = dc->getParent())
            if (auto const *function = dyn_cast<FunctionDecl>(dc))
                functions.push_back(function->getCanonicalDecl());
        return functions;
    }

    // the functions around the closures that an object of this type may have, or refer to
    std::set<FunctionDecl const *> const &makersIn(QualType type) {
        auto const [it, isNew] = makers_.try_emplace(type.getCanonicalType());
        if (isNew) {
            std::set<Type const *> visited;
            collectMakers(it->second, type, visited);
        }
        return it->second;
    }

    static void collectMakers(std::set<FunctionDecl const *> &makers, QualType type, std::set<Type const *> &visited) {
        type = type.getCanonicalType();
        while (type->isPointerType() || type->isReferenceType() || type->isArrayType())
            type = type->isArrayType() ? QualType(type->getBaseElementTypeUnsafe(), 0) : type->getPointeeType();
        auto const *record = type->getAsCXXRecordDecl();
        if (!record || !record->hasDefinition() || !visited.insert(type.getCanonicalType().getTypePtr()).second)
            return;
        if (record->isLambda())
            makers.insert_range(functionsAround(record));
        if (auto const *instance = dyn_cast<ClassTemplateSpecializationDecl>(record)) {
            auto collect = [&](this auto &&self, TemplateArgument const &argument) -> void {
                if (argument.getKind() == TemplateArgument::Type)
                    collectMakers(makers, argument.getAsType(), visited);
                else if (argument.getKind() == TemplateArgument::Pack)
                    for (auto const &element : argument.pack_elements())
                        self(element);
            };
            for (auto const &argument : instance->getTemplateArgs().asArray())
                collect(argument);
        }
        if (record->isInStdNamespace()) // what they hold is in the arguments
            return;
        for (auto const &base : record->bases())
            collectMakers(makers, base.getType(), visited);
        for (auto const *field : record->fields())
            collectMakers(makers, field->getType(), visited);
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
            return sizeOfValue(
                arg, ctx_, [&](Range const &range) { return sizeOf(range).value; }, loops_.signs(),
                loops_.signs().isNegated(symbols_.declaration(*size.variable())));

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
