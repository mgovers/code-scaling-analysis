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
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

export module csa.calls;

import csa.polynomial;
import csa.symbols;
import csa.changes;
import csa.ranges;
import csa.partitions;
import csa.loops;
import csa.summary;
import csa.library;

using namespace clang;

namespace csa {

// the overriders of each virtual method, by the canonical declaration of the overridden method
export using Overriders = std::map<CXXMethodDecl const *, std::vector<CXXMethodDecl const *>>;

// The recursion a call takes part in: what its arguments and callee cost. Implemented by csa.cost, which imports this
// module.
export class CostEvaluator {
  public:
    virtual Poly cost(Stmt const *s) = 0;
    // all iterations of `loop`, which each evaluate `parts`
    virtual Poly repeated(Loop const &loop, std::vector<Stmt const *> const &parts) = 0;
    virtual FunctionSummary const &summary(FunctionDecl const *fd) = 0;
    // Whether what `evaluate` computes is constant, with nothing left out. This does not count as a part of the current
    // function.
    virtual bool isConstant(std::function<Poly()> const &evaluate) = 0;
    // the function whose body is being analyzed
    virtual FunctionDecl const *currentFunction() const = 0;
    // The cost of the current function leaves out something that is not constant, as far as is known: the function
    // `what` of a library, or a description in parentheses.
    virtual void leaveOut(std::string what) = 0;
    // Whether to count a copy of a container that the current function makes itself. Otherwise it is left out.
    virtual bool countsCopy() = 0;

  protected:
    ~CostEvaluator() = default;
};

// In a function that depends on template parameters, operators, conversions and copies can call anything.
export constexpr char const *templateDependent = "(operations on template parameters)";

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
// These only call what they are given: they do not copy, compare or compute with elements themselves.
const std::set<std::string> callsOnly = {
    "for_each",    "any_of",       "all_of",           "none_of",  "find_if",
    "find_if_not", "find_last_if", "find_last_if_not", "count_if", "is_partitioned",
};
// these add everything to a value that they are given, which they may copy each time
const std::set<std::string> folds = {"accumulate",       "reduce",    "inner_product",
                                     "transform_reduce", "fold_left", "fold_right"};
// these set elements to a value that they are given
const std::set<std::string> fills = {"fill", "replace_if", "replace_copy_if"};
// these set elements to what a function returns
const std::set<std::string> makesElements = {
    "generate",       "transform",      "adjacent_difference",      "partial_sum",
    "inclusive_scan", "exclusive_scan", "transform_inclusive_scan", "transform_exclusive_scan",
};
// These only move or copy elements, as they are.
const std::set<std::string> copiesOnly = {
    "copy",
    "copy_backward",
    "move",
    "move_backward",
    "reverse",
    "reverse_copy",
    "rotate",
    "fill",
    "rotate_copy",
    "to",
    "swap_ranges",
    "shuffle",
    "sample",
    "shift_left",
    "shift_right",
    "uninitialized_copy",
    "uninitialized_move",
};
// these are only linear if they are given a range: `min(v)`, but not `min(a, b)` or `min({a, b})`
const std::set<std::string> linearRangeCalls = {"min", "max", "minmax"};
const std::set<std::string> nlognCalls = {"sort", "stable_sort", "partial_sort", "nth_element"};

// Member functions of strings that also go through what they are given: they look for it everywhere in the string,
// change the string from some place on, or only add or read what they are given.
const std::set<std::string> stringSearches = {
    "find", "rfind", "contains", "find_first_of", "find_last_of", "find_first_not_of", "find_last_not_of",
};
const std::set<std::string> stringChanges = {"replace", "insert", "compare"};
const std::set<std::string> stringAdditions = {"append", "assign", "operator+=", "starts_with", "ends_with"};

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
    if (isa<RecoveryExpr>(call) && isa<DeclRefExpr, MemberExpr>(callee) && !callee->isTypeDependent() &&
        !callee->getType()->isFunctionType() && !callee->getType()->isPlaceholderType() &&
        !callee->getType()->isFunctionPointerType() && !callee->getType()->isRecordType())
        return {}; // an operand, as in `sum += undeclared`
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

// Whether every instance of `record`, a class in a template, has the member functions called `name` as they are written
// in it. Not if a specialization of the class or of such a function replaces them, or can do so where it is not looked
// for.
bool isSameInAllInstances(CXXRecordDecl const *record, DeclarationName name) {
    auto const *pattern = record->getDescribedClassTemplate();
    if (!pattern || pattern->getDeclContext()->isDependentContext() || pattern->getInstantiatedFromMemberTemplate())
        return false; // a partial specialization, or inside another template
    llvm::SmallVector<ClassTemplatePartialSpecializationDecl *> partial;
    pattern->getPartialSpecializations(partial);
    auto isSpecialized = [](NamedDecl const *member) {
        auto const *fd = dyn_cast<FunctionDecl>(member);
        return fd && fd->getTemplateSpecializationKind() == TSK_ExplicitSpecialization;
    };
    return partial.empty() && std::ranges::none_of(pattern->specializations(), [&](auto const *instance) {
               return instance->isExplicitSpecialization() ||
                      std::ranges::any_of(instance->lookup(name), isSpecialized);
           });
}

// the class that `qualifier` names, if it is known
CXXRecordDecl const *recordOf(NestedNameSpecifier qualifier) {
    bool const isType = qualifier.getKind() == NestedNameSpecifier::Kind::Type;
    return isType ? recordOf(QualType{qualifier.getAsType(), 0}) : nullptr;
}

// what a dependent call to a member says about it, as in `object.Base::run(x)`
struct DependentMember {
    Expr const *base = nullptr;            // `object`, if it is written
    bool isArrow = false;                  // `object->` instead of `object.`
    CXXRecordDecl const *object = nullptr; // its class, if that is known (without a qualifier: or of what points to it)
    NestedNameSpecifier qualifier;
    DeclarationName name;
};

std::optional<DependentMember> dependentMember(Expr const *callee) {
    auto const describe = [](auto const *member, DeclarationName name) {
        auto const *base = member->isImplicitAccess() ? nullptr : member->getBase();
        // `pointer->Base::run(x)` does not call a function of a smart pointer
        bool const isKnown =
            base && !(member->getQualifier() && member->isArrow() && !member->getBaseType()->isPointerType());
        return DependentMember{.base = base,
                               .isArrow = member->isArrow(),
                               .object = isKnown ? recordOf(member->getBaseType()) : nullptr,
                               .qualifier = member->getQualifier(),
                               .name = name};
    };
    if (auto const *member = dyn_cast<CXXDependentScopeMemberExpr>(callee))
        return describe(member, member->getMember());
    if (auto const *member = dyn_cast<UnresolvedMemberExpr>(callee))
        return describe(member, member->getMemberName());
    return std::nullopt;
}

// Whether it is proven that no code runs to reach the object: it is `this->`, `name.` for a reference, or `name->` for
// a plain pointer.
bool isReachedAsIs(DependentMember const &member) {
    auto const *base = member.base ? member.base->IgnoreParenImpCasts() : nullptr;
    if (!base || isa<CXXThisExpr>(base))
        return base && member.isArrow;
    auto const *ref = dyn_cast<DeclRefExpr>(base);
    auto const *variable = ref ? dyn_cast<VarDecl>(ref->getDecl()) : nullptr;
    return variable && (member.isArrow ? variable->getType()->isPointerType() : variable->getType()->isReferenceType());
}

// Whether giving `arg` to a parameter of type `parameter` runs no code, and does not let the function change a variable
// that is given: a dependent call shows neither. That is so for numbers and pointers by value or by `const &`, and for
// an object by `const &` to the same type. What a pointer points to can still change. `isSameTemplate`: whether the
// template parameters in both types are the same ones.
bool isPassedAsIs(Expr const *arg, QualType parameter, bool isSameTemplate) {
    QualType const given = arg->getType();
    QualType const target = parameter.getNonReferenceType();
    if (parameter->isReferenceType() && !(parameter->isLValueReferenceType() && target.isConstQualified()))
        return false;
    if (given->isScalarType() && target->isScalarType())
        return true;
    return parameter->isReferenceType() && (isSameTemplate || !target->isDependentType()) &&
           ASTContext::hasSameUnqualifiedType(target, given);
}

// Whether the template parameters of `record` stand for those with the same number around a use of it as `type`: as in
// `Base<T, U>` for a `template <typename T, typename U> struct Base`, but not in `Base<U, T>`. They are only told apart
// by their number.
bool hasOwnParameters(CXXRecordDecl const *record, QualType type, ASTContext const &ctx) {
    auto const *pattern = record->getDescribedClassTemplate();
    return pattern && (ASTContext::hasSameType(type, ctx.getCanonicalTagType(record)) ||
                       ASTContext::hasSameType(type, pattern->getCanonicalInjectedSpecializationType(ctx)));
}

// The function that the dependent call `object.Base::run(x)` runs, where `record` is the class `Base`. Null unless it
// is proven that this function runs and that nothing else does:
// - `Base` is known, and all other functions with this name in it do not accept the number of arguments;
// - the function is the same in all instances of a template. That is not known of operators and conversions: a class in
//   a template does not show all of them, and those of its instances can have other names;
// - it takes no code to reach the object or to pass the arguments, and no default argument is left out;
// - it cannot change the arguments, but it can change the object and what a pointer points to, as in any other call;
// - it returns void, so that there is no result to convert, copy or destroy.
// The function may have no body.
CXXMethodDecl const *qualifiedCallee(CallExpr const *call, DependentMember const &member, CXXRecordDecl const *record) {
    DeclarationName const name = member.name;
    if (!name.isIdentifier() || !isReachedAsIs(member) || !record->hasDefinition() ||
        (record->isDependentContext() && !isSameInAllInstances(record, name)) ||
        std::ranges::any_of(call->arguments(), [](Expr const *arg) { return isa<PackExpansionExpr>(arg); }))
        return nullptr;
    CXXMethodDecl const *picked = nullptr;
    for (NamedDecl const *candidate : record->lookup(name)) {
        if (isa<UsingDecl>(candidate)) // the functions that it brings in are candidates themselves
            continue;
        auto const *fd = candidate->getUnderlyingDecl()->getAsFunction();
        if (!fd) // such as a `using` of a base that is not known
            return nullptr;
        fd = fd->getMostRecentDecl(); // with the default arguments of all declarations
        bool const isCountKnown =
            !fd->isVariadic() && !fd->hasCXXExplicitFunctionObjectParameter() &&
            std::ranges::none_of(fd->parameters(), [](auto const *parameter) { return parameter->isParameterPack(); });
        if (isCountKnown && !arityFits(fd, call->getNumArgs()))
            continue;
        auto const *method = dyn_cast<CXXMethodDecl>(candidate); // not a template, or from a `using`
        if (!isCountKnown || !method || method->isDeleted() || picked || fd->getNumParams() != call->getNumArgs())
            return nullptr;
        picked = method;
    }
    if (!picked || !picked->getReturnType()->isVoidType())
        return nullptr;
    ASTContext const &ctx = record->getASTContext();
    bool const isSameTemplate = hasOwnParameters(record, QualType{member.qualifier.getAsType(), 0}, ctx);
    bool const areAsIs =
        std::ranges::all_of(std::views::zip(call->arguments(), picked->parameters()), [&](auto const &pair) {
            auto const &[arg, parameter] = pair;
            return isPassedAsIs(arg, parameter->getType(), isSameTemplate);
        });
    return areAsIs ? picked : nullptr;
}

// whether `callee` is a member of a dependent call that says in which class it is, as in `this->Base<T>::run()`
bool isQualifiedDependentMember(Expr const *callee) {
    auto const member = dependentMember(callee);
    return member && member->qualifier;
}

// The function being called, also when the call is dependent (inside a template): members of a dependent object
// whose type is a known class template, or of the class that a qualifier names, and unqualified calls with unresolved
// overloads.
FunctionDecl const *resolveCallee(Expr const *call) {
    auto const *ce = dyn_cast<CallExpr>(call);
    if (!ce)
        return nullptr;
    if (auto const *fd = ce->getDirectCallee())
        return fd;
    std::size_t const nargs = ce->getNumArgs();
    Expr const *callee = ce->getCallee()->IgnoreParenImpCasts();
    if (auto const *u = dyn_cast<UnresolvedLookupExpr>(callee))
        return pickOverload(u->decls(), nargs);
    auto const member = dependentMember(callee);
    if (!member)
        return nullptr;
    if (member->qualifier) {
        auto const *record = recordOf(member->qualifier);
        if (record && !isInStd(record))
            return qualifiedCallee(ce, *member, record);
        // An object of the library only has bases of the library. What those do is known by name, and needs no proof.
        if (!member->object || !isInStd(member->object))
            return nullptr;
    }
    if (!member->object || !member->object->hasDefinition())
        return nullptr;
    return pickOverload(member->object->lookup(member->name), nargs);
}

// A resolved call to a function outside namespace std (and its nested namespaces) that merely shares the name of a
// standard algorithm, e.g. Boost's `iterator_core_access::equal`: not a linear algorithm. Neither is a member of a
// class outside it, or that is not known, as in `this->Base<T>::copy(x)` in a template. Other unresolved calls (in code
// with errors or in templates) still go by name.
bool isNonStandard(Expr const *call) {
    if (FunctionDecl const *fd = resolveCallee(call)) {
        for (DeclContext const *dc = fd->getDeclContext(); dc; dc = dc->getParent())
            if (dc->isStdNamespace())
                return false;
        return true;
    }
    auto const *ce = dyn_cast<CallExpr>(call);
    auto const member = ce ? dependentMember(ce->getCallee()->IgnoreParenImpCasts()) : std::nullopt;
    if (!member || !member->qualifier)
        return false;
    auto const *record = recordOf(member->qualifier);
    return !(record && isInStd(record)) && !(member->object && isInStd(member->object));
}

} // namespace

export class CallAnalyzer {
  public:
    CallAnalyzer(ASTContext const &ctx, Symbols &symbols, LoopNest &loops, Overriders overriders,
                 CostEvaluator &evaluator)
        : ctx_(ctx), symbols_(symbols), loops_(loops), overriders_(std::move(overriders)), evaluator_(evaluator),
          library_(ctx), libraryCode_(ctx, library_) {}

    // The cost of `s` if it runs a function, including its arguments and the function it calls. This is the only place
    // that decides what counts as a call. Only what looks like a call in the code adds a constant.
    std::optional<Poly> tryCost(Stmt const *s) {
        // a RecoveryExpr is a call that is unresolved because of errors, if it names a callee
        if (auto const *e = dyn_cast<Expr>(s);
            e && (isa<CallExpr>(e) || (isa<RecoveryExpr>(e) && !calleeName(e).empty())))
            return callCost(e, nullptr);
        if (isa<RecoveryExpr>(s))
            evaluator_.leaveOut("(code with errors)");
        if (auto const *construct = dyn_cast<CXXConstructExpr>(s)) {
            std::vector<Expr const *> const args{construct->arg_begin(), construct->arg_end()};
            Poly const functions = fillingCost(construct);
            // a compiler may leave out this copy: then it is not known what is copied
            bool const isOptional = construct->getConstructor()->isCopyConstructor() && construct == returnedVariable_;
            return functions + costOf(args) +
                   hiddenCallCost(construct->getConstructor(), isOptional ? std::vector<Expr const *>{} : args);
        }
        if (auto const *result = dyn_cast<ReturnStmt>(s); result && result->getNRVOCandidate() && result->getRetValue())
            returnedVariable_ = result->getRetValue()->IgnoreImplicit();
        if (auto const *inherited = dyn_cast<CXXInheritedCtorInitExpr>(s))
            return hiddenCallCost(inherited->getConstructor());
        if (auto const *temporary = dyn_cast<CXXBindTemporaryExpr>(s))
            return evaluator_.cost(temporary->getSubExpr()) + destructionCost(temporary->getType());
        if (auto const *allocation = dyn_cast<CXXNewExpr>(s))
            return newCost(allocation);
        if (auto const *deletion = dyn_cast<CXXDeleteExpr>(s))
            return deleteCost(deletion);
        if (auto const *declaration = dyn_cast<DeclStmt>(s)) {
            Poly result;
            for (auto const *part : s->children())
                result += evaluator_.cost(part);
            for (auto const *decl : declaration->decls())
                if (auto const *variable = dyn_cast<VarDecl>(decl); variable && variable->hasLocalStorage())
                    result += destructionCost(variable->getType());
            return result;
        }
        if (auto const *code = dyn_cast<AsmStmt>(s); code && !code->generateAsmString(ctx_).empty())
            return unknownCall({"asm"}, s);
        return std::nullopt;
    }

    // The cost of the functions in `view`, for something that reads each element (about) once: a function runs for
    // every element of what is on its left, with the sizes at the start. If it depends on any size, it is listed as
    // well: that can change on the way, by whatever goes through the view or by the function itself.
    //
    // Only for `std::views::transform`, written where the view is walked. Behind any other adaptor it is not known how
    // often an element is read: `join` does that again for each step in it. Functions that are not counted here are
    // listed where the view is made, see listKept.
    Poly walkCost(Expr const *view) {
        Poly result;
        for (auto next = asTransformation(view); next; next = asTransformation(next->range)) {
            auto const &[adaptor, on, function] = *next;
            if (isConstantFunction(function)) // whoever goes through the view counts a constant for each element
                continue;
            std::vector<FunctionDecl const *> called;
            Poly each;
            CXXMethodDecl const *op = nullptr;
            if (auto const *lambda = dyn_cast<LambdaExpr>(withoutCopies(function))) {
                op = calledOperator(lambda);
                if (op->isDependentContext())
                    evaluator_.leaveOut(templateDependent);
                called.push_back(op);
                each = passingCost(op);
            } else if (auto const cost = callableCost(function, called)) {
                each = *cost;
            } else {
                continue;
            }
            if (!evaluator_.isConstant([&] { return defaultsCost(called); }))
                continue;
            counted_.emplace(evaluator_.currentFunction(), function);
            Range range = describeRange(on, loops_.changes());
            range.fixedCount = fixedCount(on, ctx_);
            Loop const loop = loops_.describeAlgorithm(adaptor, range, Poly::constant(1),
                                                       op && op->getNumParams() > 0 ? op->getParamDecl(0) : nullptr);
            if (op) {
                auto const scope = loops_.enter(loop);
                each += evaluator_.cost(op->getBody());
            }
            each = each.withoutConstant();
            if (!each.terms.empty())
                evaluator_.leaveOut(std::format("({} in {}, for sizes that change on the way)", describeKept(function),
                                                nameOfCalled(adaptor, adaptor->getDirectCallee()).text));
            result += repeat(loop.iterations, loop.id, loop.partitionOf, each);
        }
        return result;
    }

    // What runs before the body of a constructor, or after that of a destructor, besides constants.
    Poly memberCost(FunctionDecl const *def) {
        Poly result;
        if (auto const *constructor = dyn_cast<CXXConstructorDecl>(def))
            for (auto const *init : constructor->inits())
                result += evaluator_.cost(init->getInit());
        if (isa<CXXDestructorDecl>(def)) {
            auto const *record = cast<CXXMethodDecl>(def)->getParent();
            for (auto const *field : record->fields())
                result += destructionCost(field->getType());
            for (auto const &base : record->bases())
                result += destructionCost(base.getType());
        }
        return result.withoutConstant();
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
    Library library_;
    LibraryCode libraryCode_;
    std::map<std::pair<VarDecl const *, bool>, Expr const *> fixedValues_; // see csa::fixedValue
    std::map<QualType, std::set<FunctionDecl const *>, TypeOrder> makers_; // see makersIn
    std::map<Symbol, bool> changes_;                                       // see isChanged
    // functions that were given to a view and are counted where that is walked, by the function that this is in: the
    // instances of a template share the expression
    std::set<std::pair<FunctionDecl const *, Expr const *>> counted_;
    std::set<FunctionDecl const *> inDefaults_; // whose default arguments are being evaluated, see defaultsCost
    Expr const *returnedVariable_ = nullptr;    // a local variable in a `return` that the caller gets without a copy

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

    // ---- what is not known ----

    // The cost of a call to `name`, which is not known. `at` is where it is.
    Poly unknownCall(Name name, Stmt const *at) {
        // it has to be readable as one name again, see Symbol::parse; `unknown(...)` is a function called `unknown`
        std::string open;
        bool readable = !name.text.empty() && name.text != "...";
        for (char const c : name.text) {
            if (c == '(' || c == '[' || c == '{') {
                open += c == '(' ? ')' : c == '[' ? ']' : '}';
            } else if (c == ')' || c == ']' || c == '}') {
                readable = readable && !open.empty() && open.back() == c;
                if (!open.empty())
                    open.pop_back();
            }
        }
        if (!readable || !open.empty())
            name = {.text = std::format("call@{}", ctx_.getSourceManager().getPresumedLineNumber(at->getBeginLoc())),
                    .place = symbols_.place(at->getSourceRange())};
        return Poly::symbol(Symbol{SizeKind::unknown, std::move(name)});
    }
    Poly unknownCall(FunctionDecl const *fd) {
        return Poly::symbol(Symbol{SizeKind::unknown, symbols_.nameOfCallee(fd)});
    }

    // what to call the function that `callee` evaluates to: a variable, a member, or an expression
    Name describeCallee(Expr const *callee) const {
        while (true) {
            callee = callee->IgnoreParenCasts()->IgnoreImplicit();
            auto const *unary = dyn_cast<UnaryOperator>(callee);
            if (!unary || (unary->getOpcode() != UO_Deref && unary->getOpcode() != UO_AddrOf))
                break;
            callee = unary->getSubExpr();
        }
        if (auto const *pointer = dyn_cast<BinaryOperator>(callee); pointer && pointer->isPtrMemOp())
            return describeCallee(pointer->getRHS()); // `(object.*function)()`
        if (auto const *ref = dyn_cast<DeclRefExpr>(callee))
            return symbols_.nameOfCallee(ref->getDecl());
        if (auto const *member = dyn_cast<MemberExpr>(callee))
            return symbols_.nameOfCallee(member->getMemberDecl());
        Name result{symbols_.print(callee)};
        if (isa<LambdaExpr>(callee)) // all lambdas with the same parameters are printed the same
            result.place = symbols_.place(callee->getBeginLoc());
        return result;
    }

    // the name of `callee`, which `call` calls; that of the object for `std::ranges::sort(v)`
    Name nameOfCalled(Expr const *call, FunctionDecl const *callee) const {
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(call); op && op->getOperator() == OO_Call)
            if (auto const *ref = dyn_cast<DeclRefExpr>(op->getArg(0)->IgnoreParenImpCasts());
                ref && isInStd(ref->getDecl()))
                return symbols_.nameOfCallee(ref->getDecl());
        return symbols_.nameOfCallee(callee);
    }

    // whether `type` is something that can be called, and that whoever gets it may call
    static bool isCallable(QualType type) {
        type = type.getNonReferenceType().getCanonicalType();
        if (type->isFunctionType() || type->isFunctionPointerType() || type->isMemberFunctionPointerType() ||
            type->isBlockPointerType())
            return true;
        auto const *record = type->getAsCXXRecordDecl();
        if (!record || !record->hasDefinition())
            return false;
        if (record->isLambda() || Library::isTypeErased(record))
            return true;
        auto &ctx = record->getASTContext();
        return !isInStd(record) && hasMember(record, ctx.DeclarationNames.getCXXOperatorName(OO_Call)) &&
               !hasMember(record, &ctx.Idents.get("begin")); // a matrix has elements at `m(row, column)`
    }
    static bool hasMember(CXXRecordDecl const *record, DeclarationName name) {
        return !record->lookup(name).empty() || std::ranges::any_of(record->bases(), [&](CXXBaseSpecifier const &base) {
            auto const *parent = base.getType()->getAsCXXRecordDecl();
            return parent && parent->hasDefinition() && hasMember(parent->getDefinition(), name);
        });
    }

    // Whether `fd` belongs to a view, and its code is constant. What a view does depends on what it is a view of, and
    // on the function that it was given, so no list can tell: it is followed through the code of the library. That is
    // only used if nothing is missing in it. Otherwise the cost has names from inside the library, which mean nothing
    // here.
    bool isThinConstant(FunctionDecl const *fd, std::vector<Expr const *> const &args) {
        bool const isPart = library_.isSystem(evaluator_.currentFunction()) && isInStd(fd);
        if (!library_.isSystem(fd) || !(isPart || Library::isOfView(fd)))
            return false;
        // the size of a `zip_view` is that of the shortest range
        return (isPart && Library::isMinimumOfWritten(fd, args)) ||
               (definition(fd) && evaluator_.isConstant([&] { return evaluator_.summary(fd).cost; }));
    }

    // The cost of the function `fd`, which has no body here that can be analyzed.
    // `name`: what to call it, if not by its own name
    Poly opaqueCallCost(FunctionDecl const *fd, std::vector<Expr const *> const &args, Name name = {}) {
        if (library_.isConstant(fd, args) || isThinConstant(fd, args)) {
            listKept(fd, args, name);
            return {};
        }
        if (auto copy = containerCopyCost(fd, args); copy && evaluator_.countsCopy())
            return *std::move(copy);
        if (name.text.empty())
            name = symbols_.nameOfCallee(fd);
        if (!definition(fd) || !library_.isSystem(fd))
            return Poly::symbol(Symbol{SizeKind::unknown, std::move(name)});
        // The library may call what it is given, which is not its own code: only a container just keeps it.
        auto const *method = dyn_cast<CXXMethodDecl>(fd);
        bool const isErased = method && Library::isTypeErased(method->getParent());
        bool const hasObject = method && !method->isStatic() && method->isOverloadedOperator();
        auto isKept = [&](Expr const *arg) {
            if (hasObject && arg == args.front()) // what it is called on is one of the arguments of an operator
                return true;
            if (!method)
                return Library::isMaker(fd);
            if (!Library::isStorage(method->getParent()))
                return false;
            auto const element = elementType(ctx_.getCanonicalTagType(method->getParent()), ctx_);
            return isa<CXXConstructorDecl>(method) || (!element.isNull() && isCallable(element)) ||
                   method->getOverloadedOperator() == OO_Equal || !isCallable(arg->getType());
        };
        if ((isErased && method->getOverloadedOperator() == OO_Call) ||
            std::ranges::any_of(args, [&](Expr const *arg) { return isCallable(arg->getType()) && !isKept(arg); }))
            return Poly::symbol(Symbol{SizeKind::unknown, std::move(name)});
        evaluator_.leaveOut(std::move(name.text));
        return {};
    }

    // ---- views ----

    // `range | std::views::transform(function)` or `std::views::transform(range, function)`
    struct Transformation {
        CallExpr const *adaptor;
        Expr const *range;
        Expr const *function;
    };

    static std::optional<Transformation> asTransformation(Expr const *e) {
        e = e->IgnoreImplicit()->IgnoreParenImpCasts();
        auto const *pipe = asPipe(e);
        if (pipe && !(pipe->getDirectCallee() && isInStd(pipe->getDirectCallee())))
            return std::nullopt;
        auto const *adaptor = pipe ? pipe->getArg(1)->IgnoreImplicit()->IgnoreParenImpCasts() : e;
        auto const *call = dyn_cast<CXXOperatorCallExpr>(adaptor);
        if (!call || call->getOperator() != OO_Call || !call->getDirectCallee() ||
            call->getNumArgs() != (pipe ? 2 : 3)) // with the object that is called
            return std::nullopt;
        auto const *object = dyn_cast<DeclRefExpr>(call->getArg(0)->IgnoreParenImpCasts());
        if (!object || !Library::isInView(object->getDecl()) ||
            object->getDecl()->getDeclName().getAsString() != "transform")
            return std::nullopt;
        return Transformation{call, pipe ? pipe->getArg(0) : call->getArg(1), call->getArg(pipe ? 1 : 2)};
    }

    // The cost of the functions in `view`, if `call` is `std::ranges::to` and makes a container of the type `made` from
    // it: that reads each element once. Another class can do anything with it.
    Poly collectingCost(Expr const *call, Expr const *view, QualType made) {
        auto const *fd = resolveCallee(call);
        if (!fd || !isInStd(fd) || isa<CXXMethodDecl>(fd) || calleeName(call) != "to" || !Library::isContainer(made))
            return {};
        return walkCost(view);
    }

    // the same for `std::vector<int>(std::from_range, view)`; what else the constructor does is not known
    Poly fillingCost(CXXConstructExpr const *construct) {
        if (construct->getNumArgs() < 2 || !Library::isContainer(construct->getType()))
            return {};
        auto const *tag = construct->getArg(0)->getType()->getAsCXXRecordDecl();
        bool const isFromRange = tag && isInStd(tag) && tag->getIdentifier() && tag->getName() == "from_range_t";
        return isFromRange ? walkCost(construct->getArg(1)) : Poly{};
    }

    // What one call of `arg` costs, which a view keeps, besides a constant. Nothing if it is not something to call.
    std::optional<Poly> keptCost(Expr const *arg, std::vector<FunctionDecl const *> &called) {
        if (auto cost = callableCost(arg, called))
            return cost;
        auto const *record = arg->getType().getNonReferenceType()->getAsCXXRecordDecl(); // such as `std::ranges::max`
        return record && record->hasDefinition() && hasMember(record, ctx_.DeclarationNames.getCXXOperatorName(OO_Call))
                   ? std::optional(objectCost(record, called, arg))
                   : std::nullopt;
    }

    // what the default arguments of `called` cost: they run in each call, and are not in the cost of the function
    Poly defaultsCost(std::vector<FunctionDecl const *> const &called) {
        Poly result;
        for (auto const *fd : called) {
            if (!inDefaults_.insert(fd).second) { // a default argument of `fd` gives `fd` to a view
                result += unknownCall(fd);
                continue;
            }
            for (auto const *parameter : fd->parameters())
                if (parameter->hasUninstantiatedDefaultArg())
                    result += unknownCall(fd);
                else if (parameter->hasDefaultArg())
                    result += evaluator_.cost(parameter->getDefaultArg());
            inDefaults_.erase(fd);
        }
        return result;
    }

    // whether calling `arg`, which a view keeps, is constant, or it is not something to call
    bool isConstantFunction(Expr const *arg) {
        return evaluator_.isConstant([&] {
            std::vector<FunctionDecl const *> called;
            Poly const cost = keptCost(arg, called).value_or(Poly{});
            return cost + defaultsCost(called);
        });
    }

    // what to call `arg`, which a view keeps
    std::string describeKept(Expr const *arg) const {
        auto const *function = withoutCopies(arg)->IgnoreParenCasts();
        if (isa<LambdaExpr>(function))
            return "lambda";
        auto const *record = isa<InitListExpr, CXXConstructExpr>(function) ? recordOf(arg->getType()) : nullptr;
        return record ? symbols_.nameOfCallee(record).text : describeCallee(function).text; // `Adder{1}`
    }

    // Making a view does not call the function that it is given. Lists that if it is not constant, unless walkCost
    // counted it: it is not known how often it runs. `fd` is what makes the view, or an adaptor, and is called `name`.
    void listKept(FunctionDecl const *fd, std::vector<Expr const *> const &args, Name const &name) {
        if (library_.isSystem(evaluator_.currentFunction()))
            return;
        auto const *function = Library::keptFunction(fd, args);
        if (function && !counted_.contains({evaluator_.currentFunction(), function}) && !isConstantFunction(function))
            evaluator_.leaveOut(std::format("({} in {})", describeKept(function),
                                            name.text.empty() ? symbols_.nameOfCallee(fd).text : name.text));
    }

    // The cost of `fd` if it is proven that all it does is copying a container of the library, element by element: a
    // copy constructor, a copy assignment, or adding a container to a container of those. Nothing if it is something
    // else, or if there is no name for the size of what is copied.
    std::optional<Poly> containerCopyCost(FunctionDecl const *fd, std::vector<Expr const *> const &args) {
        auto const *method = dyn_cast<CXXMethodDecl>(fd);
        if (!method || args.empty())
            return std::nullopt;
        QualType const type = ctx_.getCanonicalTagType(method->getParent());
        int const levels = library_.copiedLevels(type);
        if (levels == 0 || levels > 2) // more than two have sizes for which there is no name
            return std::nullopt;
        if (auto const *constructor = dyn_cast<CXXConstructorDecl>(method))
            return constructor->isCopyConstructor() ? copiedSize(args.front(), type, levels) : std::nullopt;
        if (method->isCopyAssignmentOperator()) // it also destroys what was there
            return isDestroyedInOneStep(type) ? copiedSize(args.back(), type, levels) : std::nullopt;
        // Not `emplace_back`: that can call any constructor. If the outer container has to grow, it moves the others,
        // which is one step for each. Before C++11, a vector copies them, with all that is in them.
        bool const isAdded =
            method->getIdentifier() && (method->getName() == "push_back" || method->getName() == "push_front");
        QualType const element = elementType(type, ctx_);
        if (!isAdded || !ctx_.getLangOpts().CPlusPlus11 || !isDestroyedInOneStep(element))
            return std::nullopt;
        bool const isMoved = method->getParamDecl(0)->getType()->isRValueReferenceType();
        return isMoved ? Poly{} : copiedSize(args.front(), element, 1);
    }

    bool isDestroyedInOneStep(QualType type) const {
        auto const *record = type->getAsCXXRecordDecl();
        auto const *destructor = record && record->hasDefinition() ? record->getDestructor() : nullptr;
        return destructor && library_.isConstant(destructor);
    }

    // The number of elements in `source`, a container of this `type`, and with 2 `levels` also of what is in those. It
    // is the same as for a loop over them. Nothing if there is no name for it, as in the copy constructor that the
    // compiler writes for a class, or for an object of another class that is converted: its size can be another one.
    std::optional<Poly> copiedSize(Expr const *source, QualType type, int levels) {
        // names do not show casts, so each has to be to the same type
        for (Expr const *next = source; next;) {
            source = next->IgnoreImplicit()->IgnoreParenImpCasts();
            auto const *call = dyn_cast<CXXMemberCallExpr>(source);
            if (!source->isGLValue() || !ASTContext::hasSameUnqualifiedType(source->getType(), type) ||
                (call && isa_and_nonnull<CXXConversionDecl>(call->getMethodDecl())))
                return std::nullopt;
            auto const *cast = dyn_cast<ExplicitCastExpr>(source);
            next = cast ? cast->getSubExpr() : movedFrom(source); // a constant, which cannot be moved
        }
        auto const *root = rootVariable(source);
        Name name = symbols_.name(source);
        // the iterator in `for (auto row : rows)` is implicit
        if ((root && (root->isImplicit() || !root->getIdentifier())) || name.text.contains(' '))
            return std::nullopt;
        auto size = loops_.sizeOf(Range{SizeKind::count, source}, LoopNest::PartRule::element);
        if (size.partitionOf ||
            loops_.isElement(source)) // the loop can swap each element in turn with the same large one, and copy that
            return std::nullopt;
        if (levels == 2)
            size.value += Poly::symbol(Symbol{SizeKind::total, std::move(name)});
        return std::move(size.value);
    }

    // The cost of a function that is called without a call in the code that says what the sizes in its cost are, such
    // as a constructor, or a function that an algorithm calls. If it depends on those, it is not known.
    Poly hiddenCallCost(FunctionDecl const *fd, std::vector<Expr const *> const &args = {}) {
        if (!definition(fd) || library_.isSystem(fd))
            return opaqueCallCost(fd, args);
        Poly result = evaluator_.summary(fd).cost.withoutConstant();
        bool const isSelfContained = std::ranges::all_of(result.terms, [](auto const &term) {
            return std::ranges::all_of(term.first,
                                       [](auto const &factor) { return isPlaceholder(factor.first.kind()); });
        });
        return isSelfContained ? result : unknownCall(fd);
    }

    Poly destructionCost(QualType type) {
        if (type->isDependentType() || type.isDestructedType() != QualType::DK_cxx_destructor)
            return {};
        auto const *record = type->getBaseElementTypeUnsafe()->getAsCXXRecordDecl();
        auto const *destructor = record && record->hasDefinition() ? record->getDestructor() : nullptr;
        return destructor ? hiddenCallCost(destructor) : Poly{};
    }

    // Only how many elements there are matters: making or destroying them one by one is not constant.
    Poly newCost(CXXNewExpr const *allocation) {
        Poly result;
        for (auto const *part : allocation->children())
            if (part)
                result += evaluator_.cost(part);
        if (auto const *function = allocation->getOperatorNew())
            result += hiddenCallCost(function);
        if (!allocation->isArray())
            return result;
        auto const size = allocation->getArraySize();
        auto const *construct = dyn_cast_or_null<CXXConstructExpr>(allocation->getInitializer());
        bool const isInitialized =
            allocation->hasInitializer() && !(construct && construct->getConstructor()->isTrivial());
        if (isInitialized && !(size && *size && constantSize(*size, ctx_)))
            result += unknownCall({symbols_.print(allocation)}, allocation);
        return result;
    }

    Poly deleteCost(CXXDeleteExpr const *deletion) {
        Poly result = evaluator_.cost(deletion->getArgument());
        if (auto const *function = deletion->getOperatorDelete())
            result += hiddenCallCost(function);
        QualType const type = deletion->getDestroyedType();
        if (type.isNull() || type->isDependentType() || type.isDestructedType() == QualType::DK_none)
            return result;
        if (deletion->isArrayForm())
            return result + unknownCall({symbols_.print(deletion)}, deletion);
        result += destructionCost(type);
        auto const *record = type->getAsCXXRecordDecl();
        auto const *destructor = record ? record->getDestructor() : nullptr;
        if (!destructor || !destructor->isVirtual() || record->isEffectivelyFinal())
            return result;
        auto const overriders = overridersOf(destructor);
        for (auto const *overrider : overriders)
            result += hiddenCallCost(overrider);
        if (overriders.empty() && !library_.isConstant(destructor)) // see functionCallCost
            result += unknownCall(destructor);
        return result;
    }

    std::vector<CXXMethodDecl const *> overridersOf(CXXMethodDecl const *method) const {
        auto const it = overriders_.find(method->getCanonicalDecl());
        return it == overriders_.end() ? std::vector<CXXMethodDecl const *>{} : it->second;
    }

    // The function that `call`, to the virtual function `method`, runs. Null if that depends on an object of which the
    // class is not known.
    static CXXMethodDecl const *functionThatRuns(Expr const *call, CXXMethodDecl const *method) {
        if (isQualifiedDependentMember(cast<CallExpr>(call)->getCallee()->IgnoreParenImpCasts()))
            return method;
        auto const *callee = dyn_cast<MemberExpr>(cast<CallExpr>(call)->getCallee()->IgnoreParenImpCasts());
        if (callee && callee->hasQualifier()) // `Base::run()`
            return method;
        Expr const *object = objectOf(call); // also inside a template
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(call))
            object = op->getArg(0);
        else if (auto const *member = dyn_cast<CXXMemberCallExpr>(call)) // `(object.*&Base::run)()` as well
            object = member->getImplicitObjectArgument();
        return method->getDevirtualizedMethod(object, false); // null if there is no object, unless `method` is final
    }

    // the cost of a call that does not tell which function it calls
    Poly unresolvedCallCost(Expr const *call) {
        auto const *ce = dyn_cast<CallExpr>(call);
        if (!ce) // because of errors
            return unknownCall({calleeName(call)}, call);
        Expr const *callee = ce->getCallee()->IgnoreParenImpCasts();
        if (isa<CXXPseudoDestructorExpr>(callee)) // of a number
            return {};
        if (isa<CXXOperatorCallExpr>(ce)) // of a type that is a template parameter: it says so for all of the function
            return {};
        std::vector<FunctionDecl const *> candidates;
        auto const add = [&](auto const &decls) {
            for (NamedDecl const *decl : decls)
                if (auto const *fd = dyn_cast<FunctionDecl>(
                        decl->getUnderlyingDecl()->getAsFunction() ? decl->getUnderlyingDecl()->getAsFunction() : decl))
                    candidates.push_back(fd);
        };
        if (auto const *lookup = dyn_cast<UnresolvedLookupExpr>(callee))
            // more can be found by the types of the arguments, unless it says where to look
            // or cannot be a function of the analyzed code (`__assert_fail`)
            lookup->getQualifier() || calleeName(call).starts_with("__") ? add(lookup->decls()) : void();
        else if (auto const *member = dyn_cast<UnresolvedMemberExpr>(callee))
            add(member->decls());
        else if (auto const *dependent = dyn_cast<CXXDependentScopeMemberExpr>(callee);
                 dependent && !dependent->isImplicitAccess() && !dependent->getQualifier())
            if (auto const *record = recordOf(dependent->getBaseType()); record && record->hasDefinition())
                add(record->lookup(dependent->getMember()));
        if (!candidates.empty() &&
            std::ranges::all_of(candidates, [&](FunctionDecl const *fd) { return library_.isConstant(fd); }))
            return {};
        if (candidates.size() == 1)
            return opaqueCallCost(candidates.front(), arguments(call));
        Name name{calleeName(call)};
        if (name.text.empty() || isa<DeclRefExpr, MemberExpr>(callee))
            name = describeCallee(callee);
        return unknownCall(std::move(name), call);
    }

    // What one call of the argument `arg` of an algorithm costs, besides a constant. Nothing if it is not a function
    // of the analyzed code.
    // `called`: gets the functions that can be called, as far as they are known.
    std::optional<Poly> callableCost(Expr const *arg, std::vector<FunctionDecl const *> &called) {
        QualType const type = arg->getType().getNonReferenceType().getCanonicalType();
        auto const *record = type->getAsCXXRecordDecl();
        if (!isCallable(type) || Library::isOperatorObject(record))
            return std::nullopt;
        Expr const *e = withoutCopies(arg)->IgnoreParenCasts();
        if (auto const *address = dyn_cast<UnaryOperator>(e); address && address->getOpcode() == UO_AddrOf)
            e = address->getSubExpr()->IgnoreParenCasts();
        if (auto const *ref = dyn_cast<DeclRefExpr>(e))
            if (auto const *fd = dyn_cast<FunctionDecl>(ref->getDecl())) {
                auto const *method = dyn_cast<CXXMethodDecl>(fd);
                called.push_back(fd);
                return passingCost(fd) + (method && method->isVirtual() ? unknownCall(fd) : hiddenCallCost(fd));
            }
        if (!record || Library::isTypeErased(record))
            return unknownCall(describeCallee(e), e);
        return objectCost(record, called, e);
    }

    // What one call of an object of the class `record` costs, besides a constant: all its call operators, because it is
    // not known which of them is called. `called` gets those. `at` is where it is used.
    Poly objectCost(CXXRecordDecl const *record, std::vector<FunctionDecl const *> &called, Stmt const *at) {
        Poly result;
        bool found = false;
        auto const addFunction = [&](FunctionDecl const *fd) {
            found = true;
            called.push_back(fd);
            result += passingCost(fd) + hiddenCallCost(fd);
        };
        auto const callOperator = ctx_.DeclarationNames.getCXXOperatorName(OO_Call);
        if (record->lookup(callOperator).empty())
            for (auto const &base : record->bases())
                if (auto const *parent = base.getType()->getAsCXXRecordDecl();
                    parent && parent->hasDefinition() && hasMember(parent->getDefinition(), callOperator)) {
                    found = true;
                    result += objectCost(parent->getDefinition(), called, at);
                }
        for (auto const *member : record->lookup(callOperator)) {
            auto const *function = member->getUnderlyingDecl(); // also those from a `using`
            if (auto const *pattern = dyn_cast<FunctionTemplateDecl>(function))
                for (auto const *instance : pattern->specializations())
                    addFunction(instance);
            else if (auto const *fd = dyn_cast<FunctionDecl>(function))
                addFunction(fd);
        }
        // it can be a template that is not instantiated here
        return found ? result : unknownCall(symbols_.nameOfCallee(record), at);
    }

    // What a call of `fd` by the library costs besides its body: making the parameters that are not references, and
    // destroying those and the result. A call in the code has expressions for that.
    Poly passingCost(FunctionDecl const *fd) {
        Poly result = destructionCost(fd->getReturnType());
        for (auto const *parameter : fd->parameters())
            result += copyCost(parameter->getType()) + destructionCost(parameter->getType());
        return result;
    }

    // Copying a value of this type, or moving it if it cannot be copied. All constructors that can be the one that does
    // it count, because which one does is not known.
    Poly copyCost(QualType type) {
        auto const *record = type->getAsCXXRecordDecl(); // null for a reference
        if (!record || !record->hasDefinition() || type->isDependentType())
            return {};
        record = record->getDefinition();
        Poly copy;
        Poly move;
        bool isCopied = false;
        auto const add = [&](CXXConstructorDecl const *constructor) {
            if (constructor->isDeleted() || constructor->getNumParams() == 0 ||
                constructor->getMinRequiredArguments() > 1)
                return;
            QualType const from = constructor->getParamDecl(0)->getType();
            if (!ASTContext::hasSameUnqualifiedType(from.getNonReferenceType(), type))
                return;
            isCopied = isCopied || !from->isRValueReferenceType();
            (from->isRValueReferenceType() ? move : copy) += hiddenCallCost(constructor);
        };
        for (auto const *member : record->decls())
            if (auto const *constructor = dyn_cast<CXXConstructorDecl>(member))
                add(constructor);
            else if (auto const *pattern = dyn_cast<FunctionTemplateDecl>(member))
                for (auto const *instance : pattern->specializations())
                    if (auto const *made = dyn_cast<CXXConstructorDecl>(instance);
                        made && (made->isDefined() || !pattern->getTemplatedDecl()->isDefined())) // or it is not used
                        add(made);
        return isCopied ? copy : move;
    }

    // Whether the functions `called` can take a value of one of the types `given` without converting it, which can cost
    // anything. Each vector is what one argument can call: one of them is enough, because that is the better match.
    bool takesAsIs(std::vector<FunctionDecl const *> const &called, std::vector<QualType> const &given) const {
        auto isGiven = [&](ParmVarDecl const *parameter) {
            QualType const type = parameter->getType().getNonReferenceType().getCanonicalType();
            auto const *record = type->getAsCXXRecordDecl();
            return std::ranges::any_of(given, [&](QualType from) {
                from = from.getNonReferenceType().getCanonicalType();
                auto const *source = from->getAsCXXRecordDecl();
                return ASTContext::hasSameUnqualifiedType(type, from) ||
                       (Library::isPlainValue(type) && Library::isPlainValue(from)) ||
                       (record && source && source->hasDefinition() && source->isDerivedFrom(record)) ||
                       (Library::isPlainString(record) && Library::isPlainString(source) &&
                        record->getName() == "basic_string_view");
            });
        };
        return called.empty() || std::ranges::any_of(called, [&](FunctionDecl const *fd) {
                   return std::ranges::all_of(fd->parameters(), isGiven);
               });
    }

    // Whether the cost of the algorithm `call` covers all that it does: it goes through plain ranges, and what it does
    // with an element itself is constant. `callsCode`: whether it was given a function that says what to do. `called`:
    // what each of those can call.
    bool isCovered(Expr const *call, Expr const *piped, bool callsCode,
                   std::vector<std::vector<FunctionDecl const *>> const &called) const {
        if (!resolveCallee(call))
            return false;
        std::string const name = calleeName(call);
        bool const callsOnlyCode = callsCode && callsOnly.contains(name);
        bool const areCompared = !callsCode && !copiesOnly.contains(name);
        std::set<void const *> elements;
        std::vector<QualType> given; // that a function can be called with
        bool areNumbers = true;
        auto isRange = [&](QualType type) {
            if (!Library::isPlainRange(type))
                return false;
            QualType const element = elementType(type, ctx_);
            if (!element.isNull())
                given.push_back(element);
            if (callsOnlyCode)
                return !element.isNull();
            if (!library_.isCheapElement(element, areCompared))
                return false;
            elements.insert(element.getCanonicalType().getUnqualifiedType().getAsOpaquePtr());
            areNumbers = areNumbers && Library::isPlainValue(element);
            return true;
        };
        if (auto const *range = piped ? piped : objectOf(call); range && !isRange(range->getType()))
            return false;
        auto const args = arguments(call);
        bool const isCovered = std::ranges::all_of(args, [&](Expr const *arg) {
            QualType const type = arg->getType();
            if (folds.contains(name) && (piped || arg != args.front()) && isContainer(type))
                return false;
            if (Library::isPlainRange(type) && !isCallable(type))
                return isRange(type);
            auto const *record = type.getNonReferenceType()->getAsCXXRecordDecl();
            if (folds.contains(name) && Library::isPlainValue(type)) // what it starts with
                given.push_back(type);
            return isCallable(type) || Library::isPlainValue(type) || Library::isTag(type) ||
                   Library::isOperatorObject(record);
        });
        if (folds.contains(name)) // these pass on what a function returns
            for (auto const &functions : called)
                for (auto const *fd : functions)
                    given.push_back(fd->getReturnType());
        if (!std::ranges::all_of(called, [&](auto const &functions) { return takesAsIs(functions, given); }))
            return false;
        // what a function returns is used as it is: as an element, or else as a number or a condition
        auto returnsAsIs = [&](FunctionDecl const *fd) {
            QualType const type = fd->getReturnType().getNonReferenceType().getCanonicalType().getUnqualifiedType();
            bool const makes = makesElements.contains(name);
            return name == "for_each" ||
                   (Library::isPlainValue(type) ? areNumbers || !makes
                                                : makes && elements.contains(type.getAsOpaquePtr()));
        };
        // `[](int sum, int x) {...}` converts elements of an own class, although it is also given a number
        auto const takesElements = [&](std::vector<FunctionDecl const *> const &functions) {
            return std::ranges::any_of(functions, [&](FunctionDecl const *fd) {
                return std::ranges::any_of(fd->parameters(), [](ParmVarDecl const *parameter) {
                    return !Library::isPlainValue(parameter->getType());
                });
            });
        };
        if (!std::ranges::all_of(called, [&](auto const &all) { return std::ranges::all_of(all, returnsAsIs); }) ||
            (folds.contains(name) && !areNumbers && !std::ranges::any_of(called, takesElements)) ||
            (fills.contains(name) && !areNumbers))
            return false;
        // an element that is made from something else has a constructor for that, which can do anything
        return isCovered && (name != "to" || (Library::isGrowing(call->getType()) && isRange(call->getType()))) &&
               (areNumbers || elements.size() == 1);
    }

    // whether `call`, to a function that takes either values or a range of them, is given a range
    static bool takesRange(Expr const *call) {
        auto args = arguments(call);
        std::erase_if(args, [](Expr const *arg) { return isa<CXXDefaultArgExpr>(arg); });
        if (args.empty() || (args.size() > 1 && !isa<LambdaExpr, InitListExpr>(args[1]->IgnoreParenImpCasts())))
            return false;
        return !isa<InitListExpr, CXXStdInitializerListExpr>(withoutCopies(args[0]));
    }

    Poly costOf(std::vector<Expr const *> const &expressions) {
        Poly result;
        for (auto const *e : expressions)
            result += evaluator_.cost(e);
        return result;
    }

    // `piped`: the range on the left of the `|` that `call` is the right-hand side of, if any
    Poly callCost(Expr const *call, Expr const *piped) {
        if (auto const *pipe = asPipe(call))
            return pipeCost(pipe, piped);
        // what the function is called on, or how it is found, can be a call too: `make().run()`
        Poly found;
        if (auto const *ce = dyn_cast<CallExpr>(call))
            found = evaluator_.cost(ce->getCallee());
        else
            for (auto const *part : call->children())
                found += evaluator_.cost(part);
        auto const args = arguments(call);
        Poly const functions = args.size() == 1 ? collectingCost(call, args.front(), call->getType()) : Poly{};
        Poly const cost = found.withoutConstant() + functions + costOf(args);
        bool const hasList = linearRangeCalls.contains(calleeName(call)) && takesRange(call); // of any length
        if (auto const *fd = resolveCallee(call); fd && !hasList && library_.isSystem(fd) && library_.isConstant(fd))
            return cost + Poly::constant(1); // also `count()` of a duration, which is not an algorithm
        if (auto const ofString = stringCost(call))
            return cost + Poly::constant(1) + *ofString;
        if (auto const ofContainer = associativeCost(call))
            return cost + Poly::constant(1) + *ofContainer;
        return cost + (isAlgorithm(call) ? algorithmCost(call, piped) : functionCallCost(call));
    }

    // `range | adaptor(...)`: the adaptor works on the range on the left. Each operand is costed exactly once.
    Poly pipeCost(CXXOperatorCallExpr const *pipe, Expr const *piped) {
        Expr const *lhs = pipe->getArg(0);
        auto const *fd = resolveCallee(pipe);
        bool const isAdaptor = !fd || library_.isSystem(fd); // which costs what is on its right
        auto const *right = pipe->getArg(1)->IgnoreParenImpCasts();
        Poly const functions =
            fd && isAdaptor && arguments(right).empty() ? collectingCost(right, lhs, pipe->getType()) : Poly{};
        return functions + (isAdaptor ? Poly::constant(1) + applyingCost(pipe, fd) : functionCallCost(pipe)) +
               pipedCost(lhs, piped) + pipedCost(pipe->getArg(1), lhs);
    }

    // What `range | adaptor` does besides making the adaptor, which can be more than a constant if it copies or moves
    // the range. Composing two adaptors copies or moves both. `function` is the operator, or null if that is not known.
    // Algorithms, such as `to`, count by themselves.
    Poly applyingCost(CXXOperatorCallExpr const *pipe, FunctionDecl const *function) {
        Expr const *adaptor = withoutCopies(pipe->getArg(1))->IgnoreParenImpCasts();
        if (!function || isAlgorithm(adaptor))
            return {};
        Name name; // of the adaptor, if it has one that says more than that of the operator
        auto const *ref = dyn_cast<DeclRefExpr>(adaptor);
        if (auto const *made = resolveCallee(adaptor))
            name = nameOfCalled(adaptor, made);
        else if (ref && isInStd(ref->getDecl()))
            name = symbols_.nameOfCallee(ref->getDecl());
        return opaqueCallCost(function, arguments(pipe), std::move(name));
    }

    // the cost of an operand of `|` that receives the range `piped`
    Poly pipedCost(Expr const *operand, Expr const *piped) {
        Expr const *e = operand->IgnoreParenImpCasts();
        if (piped && (asPipe(e) || isAlgorithm(e)))
            return callCost(e, piped);
        return evaluator_.cost(operand);
    }

    // The size of the text that a member function of a string is given: nothing if it is written in the code.
    Poly givenText(CXXMethodDecl const *method, std::vector<Expr const *> const &args) {
        // The first arguments of these say where to put the text: a number or iterators. They cannot be told from the
        // iterators of a text by their type, because that can be a string too.
        std::string const name = method->getDeclName().getAsString();
        std::size_t const places = name == "insert" ? 1 : name == "replace" ? 2 : 0;
        Poly result;
        for (std::size_t i = places; i < args.size() && i < method->getNumParams(); ++i) {
            QualType const type = method->getParamDecl(i)->getType().getNonReferenceType();
            if (type->isAnyCharacterType()) { // `s.append(n, 'x')`
                if (i > 0 && method->getParamDecl(i - 1)->getType()->isIntegerType())
                    result += sizeOfValue(
                        args[i - 1], ctx_,
                        [&](Range const &range) { return loops_.sizeOf(range, LoopNest::PartRule::element).value; },
                        loops_.signs());
                continue;
            }
            // of two iterators, the first one tells what they are from
            bool const isEnd =
                i > places && ASTContext::hasSameUnqualifiedType(type, method->getParamDecl(i - 1)->getType());
            if (isEnd || type->isIntegerType() || isa<CXXDefaultArgExpr>(args[i]) ||
                isa<StringLiteral>(withoutConversions(args[i])))
                continue;
            Range const range = describeRange(withoutConversions(args[i]), loops_.changes());
            result += loops_.sizeOf(range, LoopNest::PartRule::element).value;
        }
        return result;
    }

    // what a string is made from or seen as, for a parameter of another type of string
    static Expr const *withoutConversions(Expr const *e) {
        while (true) {
            e = withoutCopies(e);
            auto const *construct = dyn_cast<CXXConstructExpr>(e);
            auto const *conversion = dyn_cast<CXXMemberCallExpr>(e);
            if (construct && construct->getNumArgs() == 2 && isa<CXXDefaultArgExpr>(construct->getArg(1)))
                e = construct->getArg(0);
            else if (conversion && isa_and_nonnull<CXXConversionDecl>(conversion->getMethodDecl()))
                e = conversion->getImplicitObjectArgument();
            else if (auto const *temporary = dyn_cast<CXXFunctionalCastExpr>(e))
                e = temporary->getSubExpr();
            else
                return e;
        }
    }

    // The cost of a member function of a string that also goes through what it is given. In the worst case, a search
    // compares all of that at every place.
    std::optional<Poly> stringCost(Expr const *call) {
        auto const *method = dyn_cast_or_null<CXXMethodDecl>(resolveCallee(call));
        if (!method || !Library::isPlainString(method->getParent()))
            return std::nullopt;
        std::string const name = method->getDeclName().getAsString();
        bool const isSearch = stringSearches.contains(name);
        if (!isSearch && !stringChanges.contains(name) && !stringAdditions.contains(name))
            return std::nullopt;
        auto args = arguments(call);
        Expr const *object = objectOf(call);
        if (isa<CXXOperatorCallExpr>(call)) {
            object = args.front();
            args.erase(args.begin());
        }
        if (!object)
            return std::nullopt;
        for (auto const *parameter : method->parameters())
            if (QualType const type = parameter->getType(); !type->isIntegerType() && !Library::isPlainRange(type))
                return std::nullopt;
        Poly given = givenText(method, args);
        if (stringAdditions.contains(name))
            return given;
        Poly const each = isSearch && !given.terms.empty() ? given : Poly::constant(1);
        Loop const loop = loops_.describeAlgorithm(call, describeRange(object, loops_.changes()), each, nullptr);
        return evaluator_.repeated(loop, {}) + (isSearch ? Poly{} : given);
    }

    // The cost of a member function of an associative container that finds, adds or removes one element or one key: the
    // logarithm of the size for a tree, and a constant on average for a hash table. Nothing unless it is proven that
    // the call is one of those, see Library::associativeCall: the function that it runs has to be resolved.
    std::optional<Poly> associativeCost(Expr const *call) {
        auto const *ce = dyn_cast<CallExpr>(call);
        auto const *callee = ce ? ce->getDirectCallee() : nullptr;
        auto const does = callee ? library_.associativeCall(callee) : std::nullopt;
        Expr const *object = nullptr;
        if (auto const *member = dyn_cast<CXXMemberCallExpr>(call))
            object = member->getImplicitObjectArgument();
        else if (auto const *op = dyn_cast<CXXOperatorCallExpr>(call))
            object = op->getArg(0);
        if (!does || !object)
            return std::nullopt;

        auto const *method = cast<CXXMethodDecl>(callee);
        auto const &calls = libraryCode_.callsOf(method, does->made);
        Poly each = Poly::constant(1); // what finding the place costs per element that it looks at
        for (auto const *function : calls.perStep)
            each += hiddenCallCost(function);
        auto const policyCost = [&](std::string_view policy) {
            return unknownCall({std::format("{}::{}", qualifiedName(method->getParent(), ctx_), policy)}, call);
        };
        for (auto const policy : calls.unknownPerStep)
            each += policyCost(policy);
        object = withoutCopies(object);
        if (auto const *arrow = dyn_cast<CXXOperatorCallExpr>(object); arrow && arrow->getOperator() == OO_Arrow)
            object = withoutCopies(arrow->getArg(0));
        auto const *member = dyn_cast<MemberExpr>(ce->getCallee()->IgnoreParens());
        bool const isBehind = member && member->isArrow() && !isa<CXXThisExpr>(object->IgnoreParenImpCasts());
        Name container = symbols_.name(object);
        if (isBehind) // what a pointer or iterator is at, and not what that goes through: `*p`, as in a loop over it
            container = Name{.text = "*p", .begin = 1, .length = 1}.withRoot(container);
        Poly cost = each;
        if (does->isTree && does->searches)
            cost = logarithm(sizeOfContainer(object, container)) * each;
        if (does->visitsEqual) {
            // there is no name for how many elements are equal, except for the function that finds those
            Name const range{.text = "c.equal_range(...)", .length = 1};
            cost += Poly::symbol(Symbol{SizeKind::count, range.withRoot(container)}) * each;
        }
        for (auto const *function : calls.once)
            cost += hiddenCallCost(function);
        for (auto const policy : calls.unknownOnce)
            cost += policyCost(policy);
        // the rest is shown in the same way as for a function of which nothing is known
        return calls.isKnown ? cost : cost + opaqueCallCost(callee, arguments(call));
    }

    // The size of the container that `object` is or points to, which is called `name`: in a loop, the largest of those.
    Poly sizeOfContainer(Expr const *object, Name const &name) {
        Range const range{.kind = SizeKind::count, .what = object, .isPointee = !isContainer(object->getType())};
        Poly const size = loops_.sizeOf(range, LoopNest::PartRule::element).value;
        Symbol const &symbol = size.terms.begin()->first.begin()->first;
        return symbol.name() == symbols_.name(object) ? Poly::symbol(symbol.withName(name)) : size;
    }

    // `v` in `f(v.begin(), v.end())`, if both are known to be about the same object and no other argument can be where
    // the algorithm ends, as in `rotate(v.begin(), v.end(), last)`. Otherwise `walked`.
    Expr const *wholeRange(Expr const *call, Expr const *walked) const {
        auto const args = arguments(call);
        if (args.size() < 2 || walked != args.front())
            return walked;
        Expr const *first = withoutCopies(args[0]);
        Expr const *last = withoutCopies(args[1]);
        auto const *begin = subjectOf(first, {"begin", "cbegin"});
        auto const *end = subjectOf(last, {"end", "cend"});
        auto const isStandard = [](Expr const *e) {
            auto const *fd = resolveCallee(e);
            return fd && isInStd(fd);
        };
        if (!begin || !end || !isStandard(first) || !isStandard(last) || begin->HasSideEffects(ctx_) ||
            std::ranges::any_of(args | std::views::drop(2), [&](Expr const *arg) {
                return ASTContext::hasSameUnqualifiedType(arg->getType(), args[0]->getType());
            }))
            return walked;
        auto const profile = [&](Expr const *e) {
            llvm::FoldingSetNodeID id;
            e->IgnoreParenImpCasts()->Profile(id, ctx_, true);
            return id;
        };
        return profile(begin) == profile(end) ? begin->IgnoreParenImpCasts() : walked;
    }

    // an algorithm is a loop over its range, with the bodies of the lambdas that are passed to it inside
    Poly algorithmCost(Expr const *call, Expr const *piped) {
        // or else the object of a member function (`text.find(c)`), or the first argument that is not a lambda
        Expr const *walked = piped ? piped : objectOf(call);
        std::vector<Stmt const *> bodies;
        ParmVarDecl const *element = nullptr;
        Poly perElement; // of functions that are not written in the call
        bool callsCode = false;
        std::vector<std::vector<FunctionDecl const *>> called;
        for (auto const *a : arguments(call)) {
            // the algorithm may pass it on by value, any number of times
            QualType const type = a->getType().getNonReferenceType();
            auto const *record = isCallable(type) ? type->getAsCXXRecordDecl() : nullptr;
            if (record && !type.isTriviallyCopyableType(ctx_) &&
                (record->hasUserDeclaredCopyConstructor() || !record->defaultedCopyConstructorIsDeleted()))
                evaluator_.leaveOut("(copies of a function object)");
            std::vector<FunctionDecl const *> functions;
            auto const *lambda = dyn_cast<LambdaExpr>(a->IgnoreParenImpCasts());
            if (!lambda) {
                if (!walked) {
                    walked = a;
                } else if (auto const cost = callableCost(a, functions)) {
                    callsCode = true;
                    perElement += *cost;
                    called.push_back(std::move(functions));
                }
                continue;
            }
            callsCode = true;
            auto const *op = calledOperator(lambda);
            if (op->isDependentContext())
                evaluator_.leaveOut(templateDependent);
            else
                called.push_back({op});
            perElement += passingCost(op);
            bodies.push_back(op->getBody());
            // with more parameters it is not known which of them is the element, or how often it is passed
            if (!element && op->getNumParams() == 1)
                element = op->getParamDecl(0);
        }
        if (!isCovered(call, piped, callsCode, called)) {
            auto const *fd = resolveCallee(call);
            evaluator_.leaveOut(fd ? qualifiedName(fd, ctx_) : calleeName(call));
        }
        auto const repeated = [&](Loop const &loop) {
            return evaluator_.repeated(loop, bodies) + repeat(loop.iterations, loop.id, loop.partitionOf, perElement);
        };
        if (!walked) // no argument tells which range it is
            return repeated(loops_.describeAlgorithm(call));
        Range range = describeRange(walked, loops_.changes());
        if (resolveCallee(call)) // or else it may do something else with the range
            range.fixedCount = fixedCount(piped ? piped : wholeRange(call, walked), ctx_);
        if (!nlognCalls.contains(calleeName(call)))
            return repeated(loops_.describeAlgorithm(call, range, Poly::constant(1), element));
        Poly const comparisons = logarithm(loops_.sizeOf(range, LoopNest::PartRule::element).value);
        return repeated(loops_.describeAlgorithm(call, range, comparisons, nullptr));
    }

    // The function that calling `lambda` runs. For a generic one: the only instance, or else the template, in which
    // calls may not be resolved.
    static CXXMethodDecl const *calledOperator(LambdaExpr const *lambda) {
        if (auto const *pattern = lambda->getDependentCallOperator())
            if (auto const instances = pattern->specializations();
                std::ranges::distance(instances) == 1 && definition(*instances.begin()))
                return cast<CXXMethodDecl>(definition(*instances.begin()));
        return lambda->getCallOperator();
    }

    // a call to a function that is not an algorithm: constant, plus what the function costs
    Poly functionCallCost(Expr const *call) {
        Poly c = Poly::constant(1);
        FunctionDecl const *fd = resolveCallee(call);
        if (!fd)
            return c + unresolvedCallCost(call);
        auto const *method = dyn_cast<CXXMethodDecl>(fd);
        if (!method || !method->isVirtual())
            return c + costFor(fd, cast<CallExpr>(call));
        if (auto const *function = functionThatRuns(call, method))
            return c + costFor(function, cast<CallExpr>(call));
        if (!method->isPureVirtual())
            c += costFor(fd, cast<CallExpr>(call));
        // A virtual call may reach any overrider: add them all (an upper bound; usually there is one). Without any,
        // there probably is one in another source file.
        auto const overriders = overridersOf(method);
        for (auto const *overrider : overriders)
            c += costFor(overrider, cast<CallExpr>(call));
        if (overriders.empty() && !library_.isConstant(fd))
            c += unknownCall(fd);
        return c;
    }

    // The cost of `callee` in terms of the arguments of this call. Its other variables mean nothing here: they get the
    // name of the function in front.
    Poly costFor(FunctionDecl const *callee, CallExpr const *call) {
        FunctionDecl const *def = definition(callee);
        if (!def || library_.isSystem(callee)) {
            // `callback(x)` for a `std::function` is named after the object
            auto const *method = dyn_cast<CXXMethodDecl>(callee);
            if (isa<CXXOperatorCallExpr>(call) && method && method->getOverloadedOperator() == OO_Call &&
                Library::isTypeErased(method->getParent()))
                return unknownCall(describeCallee(call->getArg(0)), call);
            return opaqueCallCost(callee, arguments(call), nameOfCalled(call, callee));
        }
        FunctionSummary const &summary = evaluator_.summary(callee);
        Bindings bindings;
        bindArguments(bindings.arguments, summary, def, call);
        bindClosures(bindings, call);
        Poly result = inCallerTerms(summary.cost, def, bindings);
        // EXPERIMENT: a name is read as of the start of the function that prints it, so nothing may change here either
        auto const *caller = definition(evaluator_.currentFunction());
        for (auto const &[monomial, coefficient] : result.terms)
            for (auto const &[size, exponent] : monomial)
                if (size.name().isTimed && caller &&
                    loops_.changes().mayChangeElements(caller->getBody(), caller->getBody(),
                                                       size.kind() == SizeKind::plain))
                    evaluator_.leaveOut("(changes of elements behind an iterator)");
        return result;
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
                if (auto value = elementsSize(size, variable, callee, bindings, depth)) // EXPERIMENT
                    return value;
                bool const isReach = size.name().isReach; // what is below is about the element that it is at
                auto const it = bindings.arguments.find(*size.variable());
                if (it != bindings.arguments.end() && !isReach && !isChanged(size, variable))
                    if (auto value = argumentsSize(size, it->second))
                        return value;
                if (function && !isReach && isWithin(function, callee) && depth < 8) {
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

    // EXPERIMENT: `size`, which is about an element that the iterator or pointer `variable` of `callee` is at, in terms
    // of what the iterator came from: the largest of all elements there, or all of them if `size` was summed already.
    // See docs/design/iterator_element_names.md. Nothing if it is not proven where the iterator can be.
    std::optional<Poly> elementsSize(Symbol const &size, ValueDecl const *variable, FunctionDecl const *callee,
                                     Bindings &bindings, int depth) {
        if (size.isLog()) {
            auto const value = elementsSize(size.withoutLogarithm(), variable, callee, bindings, depth);
            return value ? std::optional(logarithm(*value)) : std::nullopt;
        }
        auto const *iterator = dyn_cast<VarDecl>(variable);
        if (!iterator || depth >= 8 || !owner(variable) || !isWithin(owner(variable), callee) || size.openOver() ||
            iterator->getType()->isDependentType() || isContainer(iterator->getType()) ||
            visitsOf(iterator->getType()) != Visits::elements || iterator->getType()->isArrayType())
            return std::nullopt;
        // `*p`, `p->x` and `p[...].x`: what is before the element, and after it
        Name const name = size.name();
        std::string before = name.text.substr(0, name.begin);
        std::string after = name.text.substr(name.begin + name.length);
        bool const isAll = name.isJustVariable(); // all elements: the loop over them is done
        bool const isIndexed = after.starts_with("[...]");
        if (after.starts_with("->"))
            after.replace(0, 2, ".");
        else if (isIndexed)
            after.erase(0, std::string_view{"[...]"}.size());
        else if (before.ends_with('*') && (after.empty() || after.starts_with('.')))
            before.pop_back();
        else if (!isAll)
            return std::nullopt;
        SizeKind kind = size.kind();
        if (isAll ? kind != SizeKind::total && kind != SizeKind::max
                  : kind != SizeKind::total && kind != SizeKind::max && kind != SizeKind::count &&
                        kind != SizeKind::plain)
            return std::nullopt;
        auto const given = bindings.arguments.find(*size.variable());
        bool const isGiven = given != bindings.arguments.end();
        if (isGiven && !name.isReach && !isChanged(Symbol{SizeKind::plain, symbols_.name(variable)}, variable) &&
            (isIndexed || std::ranges::any_of(given->second, [&](Expr const *argument) {
                 return !iteratedContainer(argument, loops_.changes());
             })))
            return std::nullopt; // it is always at the element that the caller names
        auto const starts = iteratorStarts(iterator, loops_.changes());
        if (!starts)
            return std::nullopt;
        bool const isElement = isAll || (kind == SizeKind::count && before.empty() && after.empty());
        if (kind == SizeKind::count)
            kind = SizeKind::max;
        auto const elementOf = [&](Name const &range, bool isReach) {
            return Symbol{kind, Name{.text = before + range.text + (isElement ? "" : "[...]") + after,
                                     .variable = range.variable,
                                     .begin = before.size() + range.begin,
                                     .length = range.length,
                                     .isReach = isReach,
                                     .isTimed = true}};
        };
        // `container` is that of a start
        auto const inContainer = [&](Starts::Container const &start) {
            Name range = symbols_.name(start.what);
            bool isReach = start.isBehind;
            if (range.text.starts_with('*') && range.begin == 1 && range.begin + range.length == range.text.size()) {
                range.text.erase(0, 1); // `(*p).begin()` is `p->begin()`
                range.begin = 0;
                isReach = true;
            }
            if (isReach)
                range.text += "[...]";
            return elementOf(range, isReach);
        };
        std::vector<Poly> values;
        auto const add = [&](Poly value) {
            if (!std::ranges::contains(values, value.terms, &Poly::terms))
                values.push_back(std::move(value));
        };
        for (auto const *parameter : starts->parameters) {
            auto const arguments = bindings.arguments.find(*symbols_.name(parameter).variable);
            if (arguments == bindings.arguments.end())
                return std::nullopt;
            for (auto const *argument : arguments->second) {
                auto const origin = iteratorStarts(argument, loops_.changes());
                if (!origin)
                    return std::nullopt;
                for (auto const *own : origin->parameters)
                    add(Poly::symbol(elementOf(symbols_.name(own), true)));
                for (auto const &start : origin->containers) {
                    Symbol const element = inContainer(start);
                    auto const part = loops_.sizeOf(Range{SizeKind::count, start.what}, LoopNest::PartRule::element)
                                          .partitionOf;
                    add(Poly::symbol(part && kind == SizeKind::total ? element.as(kind, part) : element));
                }
            }
        }
        for (auto const &start : starts->containers)
            add(inCallerTerms(Poly::symbol(inContainer(start)), callee, bindings, depth + 1));
        // the names are about the sizes at the call
        if (auto const *def = definition(owner(variable));
            def && loops_.changes().mayChangeElements(def->getBody(), def->getBody(), kind == SizeKind::plain))
            evaluator_.leaveOut("(changes of elements behind an iterator)");
        return std::ranges::fold_left(values, Poly{}, std::plus{});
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
        // A caller sees a pointer that is not constant by its own name. To look through it would make results lower:
        // that is for a change of its own.
        if (!var || (var->getType()->isPointerType() && !var->getType().isConstQualified()))
            return std::nullopt;
        bool const isOnlyCount = size.kind() == SizeKind::count && size.name().isJustVariable();
        auto [it, isNew] = fixedValues_.try_emplace({var, isOnlyCount}, nullptr);
        if (isNew)
            it->second = fixedValue(var, loops_.changes(), isOnlyCount);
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
        unsigned const offset = firstArgument(call, def);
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
        auto const *init = isa<ParmVarDecl>(var) ? nullptr : initialValue(var);
        if (isClosure && isa<ParmVarDecl>(var) && function && isWithin(evaluator_.currentFunction(), function))
            closures.passed.insert_range(makersIn(type));
        else if (isClosure && init && !var->isCXXForRangeDecl() && depth < 8)
            findClosures(closures, init, depth);
        else
            closures.unknown.insert_range(makersIn(type));
        // what a `std::function` calls is not known, but at least what it starts with can be counted
        if (record && record->isInStdNamespace() && record->getName() == "function" && init && depth < 8)
            findClosures(closures, init, depth);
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
        for (auto const argument : typeArguments(record))
            collectMakers(makers, argument, visited);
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

    // whether `p` is only used as `*p` or `p->` in `s`, or to see if it is null
    static bool isOnlyFollowed(ValueDecl const *p, Stmt const *s) {
        if (!s)
            return true;
        if (auto const *ref = dyn_cast<DeclRefExpr>(s))
            return ref->getDecl() != p;
        auto const *member = dyn_cast<MemberExpr>(s);
        auto const *unary = dyn_cast<UnaryOperator>(s);
        auto const *cast = dyn_cast<ImplicitCastExpr>(s);
        Expr const *followed = member && member->isArrow()                          ? member->getBase()
                               : unary && unary->getOpcode() == UO_Deref            ? unary->getSubExpr()
                               : cast && cast->getCastKind() == CK_PointerToBoolean ? cast->getSubExpr()
                                                                                    : nullptr;
        auto const *ref = followed ? dyn_cast<DeclRefExpr>(followed->IgnoreParenImpCasts()) : nullptr;
        return (ref && ref->getDecl() == p) ||
               std::ranges::all_of(s->children(), [&](Stmt const *child) { return isOnlyFollowed(p, child); });
    }

    // `x`, if the argument is `&x` and the function only uses its parameter as `*p` or `p->`, so that `size` is of `x`
    // and not of an element next to it
    Expr const *pointee(Symbol const &size, Expr const *arg) const {
        auto const *address = dyn_cast<UnaryOperator>(arg->IgnoreParenImpCasts());
        auto const *parameter = dyn_cast<ParmVarDecl>(symbols_.declaration(*size.variable()));
        auto const *callee = parameter ? dyn_cast<FunctionDecl>(parameter->getDeclContext()) : nullptr;
        if (!address || address->getOpcode() != UO_AddrOf || !callee || !callee->getBody())
            return nullptr;
        std::string const name = parameter->getNameAsString();
        std::string const &text = size.name().text;
        // `count(p)` is that of `p->size()`, but also that of an algorithm over `p` to `p + n`
        auto const *record = arg->getType()->getPointeeType()->getAsCXXRecordDecl();
        bool const isSize = text == name && size.kind() == SizeKind::count && record && isInStd(record) &&
                            isOnlyFollowed(parameter, callee->getBody());
        bool const isDirect = isSize || text == "*" + name || text.starts_with(name + "->");
        return isDirect && !mayChange(Symbol{SizeKind::plain, symbols_.name(parameter)}, parameter, callee->getBody())
                   ? address->getSubExpr()
                   : nullptr;
    }

    // `size`, which depends on a parameter, for the argument `arg`; nothing if the argument has no name
    std::optional<Poly> argumentSize(Symbol const &size, Expr const *arg) {
        if (size.isLog()) {
            auto const value = argumentSize(size.withoutLogarithm(), arg);
            return value ? std::optional(logarithm(*value)) : std::nullopt;
        }
        if (auto const *byDefault = dyn_cast<CXXDefaultArgExpr>(arg))
            arg = byDefault->getExpr();
        while (auto const *same = movedFrom(arg->IgnoreParenImpCasts())) // EXPERIMENT
            arg = same;
        bool const isParameter = size.name().isJustVariable();
        auto const sizeOf = [&](Range const &range) { return loops_.sizeOf(range, LoopNest::PartRule::element); };
        if (isParameter && size.kind() == SizeKind::plain)
            return sizeOfValue(
                arg, ctx_, [&](Range const &range) { return sizeOf(range).value; }, loops_.signs(),
                loops_.signs().isNegated(symbols_.declaration(*size.variable())));

        if (!keepsSizes(arg)) // another object, which is only known as the parameter
            return std::nullopt;
        if (isParameter && size.kind() == SizeKind::count &&
            (isa<StringLiteral>(withoutConversions(arg)) || writtenCount(arg, ctx_)))
            return Poly::constant(1); // written in the code
        Range const range = describeRange(arg, loops_.changes());
        Name const argument = symbols_.name(range.what);
        if (argument.text.empty())
            return std::nullopt;
        auto const *object = pointee(size, arg);
        if (isParameter && size.kind() == SizeKind::count)
            return sizeOf(object ? describeRange(object, loops_.changes()) : range).value;
        Name name = size.name().withRoot(argument);
        auto const part = sizeOf(object ? describeRange(object, loops_.changes()) : range).partitionOf;
        if (part && (size.kind() == SizeKind::plain || size.kind() == SizeKind::count)) // of something in the element
            return Poly::symbol(Symbol{SizeKind::part, std::move(name), part});
        if (part && size.kind() == SizeKind::total && !size.openOver()) // all of this part: summed over the parts
            return Poly::symbol(Symbol{SizeKind::total, std::move(name), part});
        return Poly::symbol(size.withName(std::move(name)));
    }
};

} // namespace csa
