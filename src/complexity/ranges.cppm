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
#include "llvm/ADT/APSInt.h"
#include "llvm/Support/CheckedArithmetic.h"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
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
    SizeKind kind{};
    Expr const *what{};
    std::optional<long> fixedCount = {}; // see csa::fixedCount
    bool isPointee = false;              // whether it is what `what` points to
    CallExpr const *size = nullptr;      // the call that gives the number of elements, if it is in the code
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
export Expr const *subjectOf(Expr const *e, std::initializer_list<char const *> names) {
    auto const *call = dyn_cast<CallExpr>(e);
    if (!call || isa<CXXOperatorCallExpr>(call))
        return nullptr;
    auto const isNamed = [&](DeclarationName name) { return std::ranges::contains(names, name.getAsString()); };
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

// a call to a function or function object of the standard library, as in `std::min(a, b)` or `std::ranges::min(v)`
export struct StandardCall {
    std::string name;
    std::vector<Expr const *> arguments;
};
export std::optional<StandardCall> standardCall(Expr const *e) {
    auto const *call = dyn_cast<CallExpr>(e);
    if (!call || isa<CXXMemberCallExpr>(call))
        return std::nullopt;
    NamedDecl const *callee = call->getDirectCallee();
    unsigned first = 0;
    if (auto const *op = dyn_cast<CXXOperatorCallExpr>(call)) {
        auto const *object = dyn_cast<DeclRefExpr>(op->getArg(0)->IgnoreParenImpCasts());
        if (op->getOperator() != OO_Call || !object)
            return std::nullopt;
        callee = object->getDecl();
        first = 1;
    }
    bool isStandard = false;
    for (auto const *dc = callee ? callee->getDeclContext() : nullptr; dc; dc = dc->getParent())
        isStandard = isStandard || dc->isStdNamespace();
    if (!isStandard || !callee->getIdentifier())
        return std::nullopt;
    StandardCall result{callee->getNameAsString(), {}};
    for (unsigned i = first; i < call->getNumArgs(); ++i)
        if (!isa<CXXDefaultArgExpr>(call->getArg(i)))
            result.arguments.push_back(call->getArg(i));
    return result;
}

// `{a, b}` in `std::min({a, b})`, or null
InitListExpr const *listOf(StandardCall const &call) {
    if (call.arguments.empty())
        return nullptr;
    auto const *list = dyn_cast<CXXStdInitializerListExpr>(withoutCopies(call.arguments.front()));
    return list ? dyn_cast<InitListExpr>(list->getSubExpr()->IgnoreImplicit()) : nullptr;
}

// What is known about the sign of variables, and of what is in them.
export class Signs {
  public:
    Signs(Symbols const &symbols, Changes &changes) : symbols_(symbols), places_(changes) {}

    Changes &changes() const { return places_; }

    // how a function changes something after its initialization
    enum class Change { none, countsUp, other };

    // The function that the expressions are in that are asked about next; returns the previous one. This matters for
    // what does not belong to one function: global variables and the current object.
    FunctionDecl const *setFunction(FunctionDecl const *function) { return std::exchange(function_, function); }

    FunctionDecl const *function() const { return function_; }

    // How the function changes `e` (or its elements), which is a variable, a member of the current object, or selected
    // from one of those. Anything else can be anything.
    Change changeOf(Expr const *e, bool elements = false) {
        auto const *variable = rootVariable(e);
        if (!variable && !isSelection(e))
            return Change::other;
        FunctionDecl const *function = variable ? owner(variable) : nullptr;
        if (!function)
            function = withoutLambdas(function_);
        std::string text = symbols_.print(e) + (elements ? "[...]" : "");
        auto const [it, isNew] = changes_.try_emplace({variable, function, text}, Change::other);
        FunctionDecl const *def = nullptr;
        if (isNew && function && function->hasBody(def)) {
            Uses const uses{variable, std::move(text), symbols_, def->getASTContext(), def->getBody()};
            if (uses.areReads(def->getBody()))
                it->second = Change::none;
            else if (uses.areCounts(def->getBody(), nullptr))
                it->second = Change::countsUp;
        }
        return it->second;
    }

    // whether `e` is a local variable that starts at a constant that is not negative, and only counts up from there
    bool isCounter(Expr const *e, int depth = 0) {
        auto const *ref = dyn_cast<DeclRefExpr>(e->IgnoreParenImpCasts());
        auto const *variable = ref ? dyn_cast<VarDecl>(ref->getDecl()) : nullptr;
        if (!variable || isa<ParmVarDecl>(variable) || !owner(variable) || depth > 8)
            return false;
        auto const *init = initialValue(variable);
        if (!init || init->isValueDependent())
            return false;
        auto const start = init->getIntegerConstantExpr(variable->getASTContext());
        return (start ? !start->isNegative() : isCounter(init, depth + 1)) && changeOf(ref) == Change::countsUp;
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
    Symbols const &symbols_;
    Changes &places_;
    FunctionDecl const *function_ = nullptr;
    std::map<std::tuple<ValueDecl const *, FunctionDecl const *, std::string>, Change> changes_;
    std::set<ValueDecl const *> negated_;

    // the function that `function` is a lambda in, which has the same current object
    static FunctionDecl const *withoutLambdas(FunctionDecl const *function) {
        while (auto const *method = dyn_cast_or_null<CXXMethodDecl>(function)) {
            auto const *outer = method->getParent()->isLambda()
                                    ? dyn_cast<FunctionDecl>(method->getParent()->getDeclContext())
                                    : nullptr;
            if (!outer)
                break;
            function = outer;
        }
        return function;
    }

    struct Uses {
        ValueDecl const *variable; // or null for the current object
        std::string text;          // the variable, or what is selected from it
        Symbols const &symbols;
        ASTContext const &ctx;
        Stmt const *function; // its body

        bool areReads(Stmt const *s) const {
            return !mayChange(Symbol{SizeKind::plain, {text}}, variable, s, function);
        }

        // whether `s`, which is a part of `parent`, does nothing else to it than `++i` or `i += 2`
        bool areCounts(Stmt const *s, Stmt const *parent) const {
            if (!s || areReads(s))
                return true;
            if (auto const *lambda = dyn_cast<LambdaExpr>(s))
                return areCounts(lambda->getBody(), s) &&
                       std::ranges::all_of(lambda->captures(), [&](LambdaCapture const &capture) {
                           auto const *init =
                               capture.capturesVariable() ? dyn_cast<VarDecl>(capture.getCapturedVar()) : nullptr;
                           return !init || !init->isInitCapture() || areReads(init->getInit());
                       });
            if (auto const *e = dyn_cast<Expr>(s); e && isCount(e)) {
                auto const *cast = dyn_cast_or_null<ImplicitCastExpr>(parent);
                auto const *comma = dyn_cast_or_null<BinaryOperator>(parent);
                // its value may be used, but not the variable that it refers to
                return !e->isGLValue() || (cast && cast->getCastKind() == CK_LValueToRValue) ||
                       (comma && comma->getOpcode() == BO_Comma && comma->getLHS() == e) ||
                       isa_and_nonnull<CompoundStmt, IfStmt, ForStmt, WhileStmt, DoStmt, CXXForRangeStmt>(parent);
            }
            if (isa<DeclRefExpr, CXXThisExpr>(s))
                return false;
            if (auto const *comma = dyn_cast<BinaryOperator>(s); // its value is that of the right side
                comma && comma->getOpcode() == BO_Comma && comma->isGLValue())
                return areCounts(comma->getLHS(), s) && areCounts(comma->getRHS(), parent);
            return std::ranges::all_of(s->children(), [&](Stmt const *child) { return areCounts(child, s); });
        }

        // an unsigned difference can stand for something negative
        static bool subtracts(Stmt const *s) {
            auto const *bin = dyn_cast_or_null<BinaryOperator>(s);
            auto const *unary = dyn_cast_or_null<UnaryOperator>(s);
            return (bin && bin->getOpcode() == BO_Sub) || (unary && unary->getOpcode() == UO_Minus) ||
                   (s && std::ranges::any_of(s->children(), subtracts));
        }

        bool isCount(Expr const *e) const {
            auto const isCounted = [&](Expr const *operand) {
                operand = operand->IgnoreParens();
                return isa<DeclRefExpr, MemberExpr>(operand) && rootVariable(operand) == variable &&
                       symbols.print(operand) == text;
            };
            if (auto const *unary = dyn_cast<UnaryOperator>(e))
                return unary->isIncrementOp() && isCounted(unary->getSubExpr());
            auto const *bin = dyn_cast<BinaryOperator>(e);
            if (!bin || bin->getOpcode() != BO_AddAssign || !isCounted(bin->getLHS()) || !areReads(bin->getRHS()))
                return false;
            Expr const *step = bin->getRHS()->IgnoreParenImpCasts();
            if (step->isValueDependent())
                return false;
            if (auto const value = step->getIntegerConstantExpr(ctx))
                return !value->isNegative();
            return step->getType()->isUnsignedIntegerType() && !subtracts(step); // like a size
        }
    };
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

} // namespace

// The body of the function that `variable` is local to, or null
Stmt const *bodyAround(ValueDecl const *variable) {
    auto const *function = owner(variable);
    FunctionDecl const *def = nullptr;
    return function && function->hasBody(def) ? def->getBody() : nullptr;
}

// `v` in `v.begin()`, `v.end()`, `std::begin(v)` or `v.data()`, or null
Expr const *containerOfPlace(Expr const *e) {
    auto const *container =
        subjectOf(e, {"begin", "end", "cbegin", "cend", "data", "rbegin", "rend", "crbegin", "crend"});
    return container ? withoutCopies(container) : nullptr;
}

// What `e` is some elements away from: `it` for `it + n`, or for itself. Inside a template the type of an offset may
// not be known: what is left has to turn out to be an iterator.
Expr const *withoutOffsets(Expr const *e) {
    e = withoutCopies(e);
    while (auto const *base = offsetFrom(e, [](Expr const *n) { return n->isTypeDependent() || isInteger(n); }))
        e = withoutCopies(base);
    return e;
}

// the variable that `e` is, if that can be an iterator or pointer and is not a parameter, or null
VarDecl const *iteratorVariable(Expr const *e) {
    auto const *ref = dyn_cast<DeclRefExpr>(e);
    auto const *variable = ref ? dyn_cast<VarDecl>(ref->getDecl()) : nullptr;
    return variable && !isa<ParmVarDecl>(variable) && !isContainer(variable->getType()) ? variable : nullptr;
}

// The container that `e` is an iterator of if no variable has changed since it was initialized, or null: look through
// iterator variables, offsets and begin()/end()/data() (`first = v.begin() + 2`).
Expr const *firstContainer(Expr const *e, int depth = 0) {
    e = withoutOffsets(e);
    if (auto const *container = containerOfPlace(e))
        return container;
    auto const *variable = iteratorVariable(e);
    auto const *init = variable && depth < 8 ? initialValue(variable) : nullptr;
    return init ? firstContainer(init, depth + 1) : nullptr;
}

// Proves that an iterator or pointer leads to `container`, which is where the initializers lead (see firstContainer).
// That is so if all variables that it can come from start there, and never get anything else.
class Origin {
  public:
    Origin(Expr const *container, Changes &changes) : container_(container), changes_(changes) {}

    bool isOf(VarDecl const *variable) {
        bool result = isOfVariable(variable);
        while (result && !open_.empty()) {
            current_ = open_.back();
            open_.pop_back();
            result = staysInside(current_);
        }
        if (result) {
            for (auto const *seen : from_ | std::views::keys)
                changes_.areInside().insert_or_assign(seen, true);
        } else { // what gets its value from one that can leave can leave as well
            for (auto const *seen = current_; seen; seen = from_.at(seen))
                if (startsInside(seen))
                    changes_.areInside().insert_or_assign(seen, false);
        }
        return result;
    }

  private:
    Expr const *container_;
    Changes &changes_;
    std::map<VarDecl const *, VarDecl const *> from_; // the variables that were seen, with the one that led to each
    std::vector<VarDecl const *> open_;               // those to look at, instead of a recursion: there can be many
    VarDecl const *current_ = nullptr;

    bool startsInside(VarDecl const *variable) const {
        auto const *init = initialValue(variable);
        auto const *first = init ? firstContainer(init) : nullptr;
        return first && isSame(first, container_);
    }

    // one that was seen before only gets what the others have, which is looked at already
    bool isOfVariable(VarDecl const *variable) {
        if (from_.contains(variable))
            return true;
        auto const &known = changes_.areInside();
        if (auto const found = known.find(variable); found != known.end() && startsInside(variable))
            return found->second;
        from_.emplace(variable, current_);
        open_.push_back(variable);
        return true;
    }

    // whether `e` leads to the container if the variables in `open_` do
    bool isOf(Expr const *e) {
        if (auto const *cast = dyn_cast<CastExpr>(e->IgnoreParens()); cast && cast->getCastKind() == CK_NullToPointer)
            return true; // nothing can be done with it
        e = withoutOffsets(e);
        if (auto const *container = containerOfPlace(e))
            return isSame(container, container_);
        if (auto const *conditional = dyn_cast<ConditionalOperator>(e))
            return isOf(conditional->getTrueExpr()) && isOf(conditional->getFalseExpr());
        if (e->getType()->isArrayType())
            return isSame(e, container_);
        if (isEmpty(e))
            return true;
        if (auto const *list = dyn_cast<InitListExpr>(e))
            return list->getNumInits() == 1 && isOf(list->getInit(0));
        if (auto const *cast = dyn_cast<ExplicitCastExpr>(e))
            return (cast->getCastKind() == CK_NoOp || cast->getCastKind() == CK_ConstructorConversion) &&
                   isOf(cast->getSubExpr());
        if (auto const op = operation(e)) {
            if (op->kind == OO_Amp && !op->rhs)
                return isPlaceOf(op->lhs->IgnoreParenImpCasts());
            if (op->kind == OO_Equal)
                return isOf(op->rhs);
            return llvm::is_contained({OO_PlusPlus, OO_MinusMinus, OO_PlusEqual, OO_MinusEqual}, op->kind) &&
                   isOf(op->lhs);
        }
        if (auto const *call = dyn_cast<CallExpr>(e))
            return isResultOf(call, e->getType());
        // `.first` and `.second` of a pair that a call gives
        auto const *member = dyn_cast<MemberExpr>(e);
        auto const *pair = member ? member->getBase()->getType()->getAsCXXRecordDecl() : nullptr;
        if (pair && pair->isInStdNamespace() && pair->getName() == "pair")
            if (auto const *call = dyn_cast<CallExpr>(withoutCopies(member->getBase())))
                return isResultOf(call, e->getType());
        auto const *variable = iteratorVariable(e);
        return variable && isOfVariable(variable);
    }

    // whether `e` is a pointer, or an iterator of the standard library, that leads nowhere: `{}` or `It()`
    static bool isEmpty(Expr const *e) {
        if (auto const *list = dyn_cast<InitListExpr>(e))
            return list->getNumInits() == 0;
        if (auto const *made = dyn_cast<CXXConstructExpr>(e)) {
            auto const &sources = made->getConstructor()->getASTContext().getSourceManager();
            return made->getNumArgs() == 0 && sources.isInSystemHeader(made->getConstructor()->getLocation());
        }
        return isa<CXXScalarValueInitExpr, ImplicitValueInitExpr>(e);
    }

    bool staysInside(VarDecl const *variable) {
        auto const *function = owner(variable);
        // Most uses are not known yet. The result says so, except for what a generic lambda does with variables around
        // it.
        if (function && function->isDependentContext())
            return true;
        auto const *init = initialValue(variable);
        if (!init || !isOf(init))
            return false;
        if (!variable->hasLocalStorage()) // a `static` one in a function can be from an earlier call
            return !function && variable->getType().getNonReferenceType().isConstQualified();
        auto const *body = bodyAround(variable);
        return body && !changes_.mayLeave(variable, body, [this](Expr const *value) { return isOf(value); });
    }

    // whether `element` is one of the container: `v[i]`, `*it` or `it[i]`
    bool isPlaceOf(Expr const *element) {
        auto const *from = isa<MemberExpr>(element) ? nullptr : selectedFrom(element);
        if (!from)
            return false;
        from = from->IgnoreParenImpCasts();
        auto const *record = from->getType()->getAsCXXRecordDecl();
        if (from->getType()->isArrayType() || (record && record->isInStdNamespace() && isContainer(from->getType())))
            return isSame(from, container_);
        return isOf(from);
    }

    // Whether `call`, or the part of type `type` of the pair that it gives, is a place in the container because of what
    // a function of the standard library does.
    bool isResultOf(CallExpr const *call, QualType type) {
        if (auto const *same = movedFrom(call))
            return isOf(same);
        if (auto const *member = dyn_cast<CXXMemberCallExpr>(call)) {
            auto const *method = member->getMethodDecl();
            auto const *object = member->getImplicitObjectArgument();
            if (!method || !method->getParent()->isInStdNamespace() || !method->getIdentifier())
                return false;
            static std::set<std::string> const places{"erase",        "insert",          "emplace",     "try_emplace",
                                                      "find",         "lower_bound",     "upper_bound", "equal_range",
                                                      "emplace_hint", "insert_or_assign"};
            return method->getName() == "base" // of a reverse iterator
                       ? isOf(object)
                       : places.contains(method->getName().str()) &&
                             (isSame(object, container_) || (call->getNumArgs() > 0 && isOf(call->getArg(0))));
        }
        auto const standard = standardCall(call);
        if (!standard || standard->arguments.empty())
            return false;
        auto const &[name, arguments] = *standard;
        auto const *front = arguments.front();
        if (name == "addressof")
            return isPlaceOf(front->IgnoreParenImpCasts());
        if (name == "to_address")
            return isOf(front);
        auto const isPlace = [&](Expr const *argument) {
            return ASTContext::hasSameUnqualifiedType(argument->getType(), type);
        };
        if (name == "min" || name == "max")
            return arguments.size() > 1 && isPlace(front) && isOf(front) && isOf(arguments[1]);
        // These give a place in the range that is given as a whole, or that the first place is in. What they look for
        // can be an iterator as well.
        static std::set<std::string> const searches{"begin",
                                                    "end",
                                                    "cbegin",
                                                    "cend",
                                                    "data",
                                                    "rbegin",
                                                    "rend",
                                                    "next",
                                                    "prev",
                                                    "find",
                                                    "find_if",
                                                    "find_if_not",
                                                    "find_first_of",
                                                    "find_end",
                                                    "adjacent_find",
                                                    "search",
                                                    "search_n",
                                                    "lower_bound",
                                                    "upper_bound",
                                                    "equal_range",
                                                    "partition_point",
                                                    "min_element",
                                                    "max_element",
                                                    "minmax_element",
                                                    "is_sorted_until",
                                                    "is_heap_until",
                                                    "unique",
                                                    "remove",
                                                    "remove_if",
                                                    "rotate",
                                                    "shift_left",
                                                    "shift_right",
                                                    "partition",
                                                    "stable_partition",
                                                    "fill_n",
                                                    "generate_n"};
        if (searches.contains(name)) {
            if (front->getType()->isArrayType() || isContainer(front->getType()))
                return isSame(front, container_);
            auto const first = std::ranges::find_if(arguments, isPlace);
            return first != arguments.end() && isOf(*first);
        }
        // these give a place in what they wrote, which starts or ends at the last place
        static std::set<std::string> const writers{"copy",
                                                   "copy_if",
                                                   "copy_n",
                                                   "copy_backward",
                                                   "move",
                                                   "move_backward",
                                                   "swap_ranges",
                                                   "transform",
                                                   "merge",
                                                   "remove_copy",
                                                   "remove_copy_if",
                                                   "replace_copy",
                                                   "replace_copy_if",
                                                   "unique_copy",
                                                   "reverse_copy",
                                                   "rotate_copy",
                                                   "partial_sum",
                                                   "adjacent_difference",
                                                   "inclusive_scan",
                                                   "exclusive_scan",
                                                   "partial_sort_copy",
                                                   "set_union",
                                                   "set_intersection",
                                                   "set_difference",
                                                   "set_symmetric_difference"};
        auto const last = std::ranges::find_if(arguments | std::views::reverse, isPlace);
        return writers.contains(name) && last != arguments.rend() && isOf(*last);
    }

    // `this` for `*this`, so that `(*this).v` is the same as `v`
    static Expr const *withoutThis(Expr const *e) {
        auto const *pointee = dyn_cast<UnaryOperator>(e);
        return pointee && isa<CXXThisExpr>(pointee->getSubExpr()->IgnoreParenImpCasts())
                   ? pointee->getSubExpr()->IgnoreParenImpCasts()
                   : e;
    }

    // Whether `a` and `b` are the same object, and not only the same code: another element or another pointee can have
    // the same name.
    bool isSame(Expr const *a, Expr const *b) const {
        a = withoutThis(a->IgnoreParenImpCasts());
        b = withoutThis(b->IgnoreParenImpCasts());
        if (a == b)
            return true;
        if (isa<CXXThisExpr>(a))
            return isa<CXXThisExpr>(b);
        if (auto const *member = dyn_cast<MemberExpr>(a)) {
            auto const *other = dyn_cast<MemberExpr>(b);
            return other && member->getMemberDecl() == other->getMemberDecl() && !a->getType()->isPointerType() &&
                   isSame(member->getBase(), other->getBase());
        }
        if (auto const *pointee = dyn_cast<UnaryOperator>(a)) { // `*p`: no other one gives a container
            auto const *other = dyn_cast<UnaryOperator>(b);
            return other && !a->getType()->isPointerType() && isSame(pointee->getSubExpr(), other->getSubExpr());
        }
        auto const *ref = dyn_cast<DeclRefExpr>(a);
        auto const *other = dyn_cast<DeclRefExpr>(b);
        if (!ref || !other || ref->getDecl() != other->getDecl())
            return false;
        auto const *body = bodyAround(ref->getDecl());
        return !a->getType()->isPointerType() ||
               (body && !changes_.mayChange(Place{.variable = ref->getDecl()}, body, body));
    }
};

// The container that `e` is proven to be an iterator of, or null.
export Expr const *iteratedContainer(Expr const *e, Changes &changes) {
    auto const *container = firstContainer(e);
    e = withoutOffsets(e);
    auto const *variable = iteratorVariable(e);
    if (!container || !variable)
        return container;
    auto const known = changes.areInside().find(variable);
    bool const isInside =
        known != changes.areInside().end() ? known->second : Origin{container, changes}.isOf(variable);
    return isInside ? container : nullptr;
}

// Whether `e` was an iterator of a container at first, but can be one of another now: nothing is known about where it
// is.
export bool mayHaveLeft(Expr const *e, Changes &changes) { return firstContainer(e) && !iteratedContainer(e, changes); }

// What a range, or an iterator into one, ranges over. A local container is itself, not what it was initialized with.
export Range describeRange(Expr const *e, Changes &changes) {
    if (auto const *container = iteratedContainer(e, changes))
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

// The value of `e`, if that is proven to be the same positive number each time: a constant, or what a function returns
// that does nothing else than return such a value. Another function than the one that is called can run if it is
// virtual or weak, or if it is in a template that is not instantiated: a specialization can replace it.
export std::optional<std::int64_t> fixedNumber(Expr const *e, ASTContext const &ctx, int depth = 0) {
    e = e->IgnoreParens();
    if (depth > 32 || e->isTypeDependent() || e->isValueDependent() || !e->getType()->isIntegerType())
        return std::nullopt;
    std::optional<std::int64_t> value;
    // not as a constant expression: `std::is_constant_evaluated()` is false when the code runs
    if (Expr::EvalResult result; e->EvaluateAsInt(result, ctx)) {
        auto const &number = result.Val.getInt();
        value = number.isRepresentableByInt64() ? std::optional(number.getExtValue()) : std::nullopt;
    } else if (auto const *full = dyn_cast<FullExpr>(e)) {
        value = fixedNumber(full->getSubExpr(), ctx, depth + 1);
    } else if (auto const *cast = dyn_cast<CastExpr>(e)) {
        value = fixedNumber(cast->getSubExpr(), ctx, depth + 1);
    } else if (auto const *bin = dyn_cast<BinaryOperator>(e); bin && bin->getOpcode() == BO_Mul) {
        if (auto const lhs = fixedNumber(bin->getLHS(), ctx, depth + 1))
            if (auto const rhs = fixedNumber(bin->getRHS(), ctx, depth + 1))
                value = llvm::checkedMul(*lhs, *rhs);
    } else if (auto const *conditional = dyn_cast<ConditionalOperator>(e)) {
        if (bool isTrue = false; conditional->getCond()->EvaluateAsBooleanCondition(isTrue, ctx))
            value = fixedNumber(isTrue ? conditional->getTrueExpr() : conditional->getFalseExpr(), ctx, depth + 1);
    } else if (auto const *call = dyn_cast<CallExpr>(e)) {
        auto const *callee = call->getDirectCallee();
        auto const *method = dyn_cast_or_null<CXXMethodDecl>(callee);
        FunctionDecl const *def = nullptr;
        if (!callee || (method && method->isVirtual()) || callee->isWeak() || !callee->hasBody(def) ||
            def->isDependentContext())
            return std::nullopt;
        auto const *body = dyn_cast<CompoundStmt>(def->getBody());
        auto const *only = body && body->size() == 1 ? dyn_cast<ReturnStmt>(body->body_front()) : nullptr;
        if (only && only->getRetValue())
            value = fixedNumber(only->getRetValue(), ctx, depth + 1);
    }
    bool const isKept = value && *value > 0 &&
                        llvm::APSInt::get(*value).getSignificantBits() <=
                            ctx.getIntWidth(e->getType()) + e->getType()->isUnsignedIntegerType();
    return isKept ? value : std::nullopt;
}

// The number of elements of a list that is written out, as in `for (int x : {from, to})`, as a number of iterations
export std::optional<long> writtenCount(Expr const *e, ASTContext const &ctx) {
    auto const *list = dyn_cast<CXXStdInitializerListExpr>(e->IgnoreImplicit()->IgnoreParenImpCasts());
    auto const *array = list ? ctx.getAsConstantArrayType(list->getSubExpr()->getType()) : nullptr;
    return array ? std::optional(std::max<long>(array->getSExtSize(), 1)) : std::nullopt;
}

// The same for the range `e`, also if the number is a part of its type. `e` has to be all that is walked: an iterator
// can go on into the next row of an array of arrays.
export std::optional<long> fixedCount(Expr const *e, ASTContext const &ctx) {
    QualType const type = e->getType().getNonReferenceType();
    if (auto const *array = ctx.getAsConstantArrayType(type))
        return std::max<long>(array->getSExtSize(), 1);
    auto const *record = dyn_cast_or_null<ClassTemplateSpecializationDecl>(type->getAsCXXRecordDecl());
    if (!record || !record->isInStdNamespace() || (record->getName() != "array" && record->getName() != "span"))
        return writtenCount(e, ctx);
    auto const &extent = record->getTemplateArgs()[1];
    // `std::dynamic_extent` is too large
    bool const isFixed =
        extent.getKind() == TemplateArgument::Integral && extent.getAsIntegral().isRepresentableByInt64();
    return isFixed ? std::optional(std::max<long>(extent.getAsIntegral().getExtValue(), 1)) : std::nullopt;
}

// The size of a bound or an argument, up to a constant offset: an arithmetic expression becomes a polynomial, in which
// `sizeOf` gives the size of everything that is not arithmetic. What is subtracted makes a value smaller, so a
// difference is at most what is subtracted from, unless the code shows that it subtracts something negative.
template <class SizeOf> class ValueSize {
  public:
    ValueSize(ASTContext const &ctx, SizeOf const &sizeOf, Signs &signs) : ctx_(ctx), sizeOf_(sizeOf), signs_(signs) {}

    Poly size(Expr const *e) const {
        e = e->IgnoreParenImpCasts();
        if (auto const it = sizes_.find(e); it != sizes_.end())
            return it->second;
        Poly result = computeSize(e);
        sizes_.insert_or_assign(e, result);
        return result;
    }

    // the size of `e` or `-e`, whichever is larger
    Poly sizeOfEither(Expr const *e) const {
        signs_.addNegated(e);
        auto const other = negative(e);
        return other ? size(e) + *other : size(e);
    }

    // The size of `to - from`. As in any difference, `from` matters only if the code shows that it can be negative.
    Poly distance(Expr const *from, Expr const *to) const {
        auto const evaluated = [&](Expr const *e) {
            return e->isValueDependent() ? std::nullopt : e->getIntegerConstantExpr(ctx_);
        };
        auto const start = evaluated(from);
        auto const end = evaluated(to);
        if (start && end && start->isNegative())
            return Poly::constant(std::max<long>(end->getExtValue() - start->getExtValue(), 1));
        if (end && !end->isStrictlyPositive() && !start)
            return sizeOfEither(from);
        auto const before = negative(from);
        return before ? size(to) + *before : size(to);
    }

  private:
    // the size of `-e`, see negative
    struct Negative {
        std::optional<Poly> size;
        bool hasNoName{}; // it depends on something that only has a description
    };

    ASTContext const &ctx_;
    SizeOf const &sizeOf_;
    Signs &signs_;
    mutable int depth_ = 0;          // of initializers of variables
    mutable bool hasNoName_ = false; // see Negative, for what is being computed
    // What is known already: without this, the time doubles with every level of an expression, and is multiplied by the
    // number of times that a variable is used with every variable that is computed from another one.
    mutable std::map<Expr const *, Poly> sizes_;
    mutable std::map<std::pair<Expr const *, bool>, Negative> negatives_; // the bool: inside an initializer
    mutable std::map<VarDecl const *, std::optional<Poly>> initial_;      // for -v, by the initializer of v

    Poly computeSize(Expr const *e) const {
        if (auto const constant = constantOf(e))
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
                auto const minusLhs = negative(lhs);
                auto const minusRhs = negative(rhs);
                auto const both = minusLhs && minusRhs ? product(*minusLhs, *minusRhs) : Poly{};
                auto const result = product(size(lhs), size(rhs));
                return result && both ? *result + *both : sizeOf_(Range{SizeKind::plain, e});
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
            return sizeOf_(Range{
                .kind = SizeKind::count, .what = container->IgnoreParenImpCasts(), .size = dyn_cast<CallExpr>(e)});
        return sizeOf_(Range{SizeKind::plain, e});
    }

    std::optional<long> constantOf(Expr const *e) const {
        auto const constant = constantSize(e, ctx_);
        return constant ? constant : fixedNumber(e, ctx_);
    }

    bool isConstant(Expr const *e) const { return constantOf(e->IgnoreParenImpCasts()).has_value(); }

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

    // nothing if it is too long to write out
    static std::optional<Poly> product(Poly const &a, Poly const &b) {
        bool const isShort = a.terms.size() <= 1 || b.terms.size() <= 1 || (a.isSmall(2) && b.isSmall(2));
        return isShort ? std::optional(a * b) : std::nullopt;
    }

    static std::optional<Poly> sum(std::optional<Poly> const &a, std::optional<Poly> const &b) {
        return a && b ? std::optional(*a + *b) : a ? a : b;
    }

    // `x` in `int n = x`, `int n(x)` and `int n{x}`, or null (see initialValue)
    static Expr const *initializer(VarDecl const *variable) {
        Expr const *init = initialValue(variable);
        if (auto const *list = dyn_cast_or_null<InitListExpr>(init); list && list->getNumInits() == 1)
            init = list->getInit(0);
        return init;
    }

    // whether `e` is the smallest element of something, or an iterator to it: those can be anything
    bool isSmallestElement(Expr const *e, int depth = 0) const {
        for (; e && depth < 8; e = selectedFrom(e)) {
            e = withoutCopies(e)->IgnoreParenCasts();
            if (auto const call = standardCall(e))
                return call->name == "min_element" || call->name == "minmax_element" ||
                       ((call->name == "min" || call->name == "minmax") && call->arguments.size() == 1 &&
                        !listOf(*call));
            if (auto const *ref = dyn_cast<DeclRefExpr>(e)) {
                auto const *binding = dyn_cast<BindingDecl>(ref->getDecl()); // it can be any part of the result
                auto const *variable =
                    dyn_cast_or_null<VarDecl>(binding ? binding->getDecomposedDecl() : ref->getDecl());
                return variable && !isa<ParmVarDecl>(variable) && owner(variable) && variable->hasInit() &&
                       !variable->isCXXForRangeDecl() && isSmallestElement(initialValue(variable), depth + 1);
            }
        }
        return false;
    }

    // whether `e` is a size or a distance, or something else that is computed and never negative
    static bool isNeverNegative(Expr const *e) {
        using Names = std::initializer_list<std::string_view>;
        if (subjectOf(e, {"size", "ssize", "length"}))
            return true;
        // the distance between two pointers or iterators
        if (auto const *bin = dyn_cast<BinaryOperator>(e); bin && bin->getOpcode() == BO_Sub)
            return bin->getLHS()->getType()->isPointerType();
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(e); op && op->getOperator() == OO_Minus)
            return op->getNumArgs() == 2;
        if (auto const call = standardCall(e))
            return std::ranges::contains(Names{"abs", "fabs", "sqrt", "size", "ssize", "distance", "count", "count_if"},
                                         call->name);
        auto const *call = dyn_cast<CallExpr>(e);
        auto const *callee = call ? call->getDirectCallee() : nullptr;
        return callee && callee->isExternC() &&
               std::ranges::contains(Names{"abs", "labs", "llabs", "fabs", "sqrt"}, callee->getNameAsString());
    }

    // whether `e` is a call that computes something, unlike one that selects an element: `grid(row, column)`
    static bool isComputed(Expr const *e) {
        auto const *op = dyn_cast<CXXOperatorCallExpr>(e);
        if (!op || op->getOperator() != OO_Call)
            return false;
        auto const *record = op->getArg(0)->getType()->getAsCXXRecordDecl();
        return record && record->isLambda();
    }

    // The size of `-e` for a leaf of an expression. It is nothing for what is not negative as far as the function can
    // tell: a size, something that only counts up, and what it gets from elsewhere and does not change (a parameter, a
    // member, a global variable, or an element of those). The initializer decides for a local variable that it does
    // not change. Anything else can be negative.
    std::optional<Poly> negativeLeaf(Expr const *e) const {
        if (auto const *conditional = dyn_cast<ConditionalOperator>(e))
            return sum(negative(conditional->getTrueExpr()), negative(conditional->getFalseExpr()));
        if (auto const *unary = dyn_cast<UnaryOperator>(e); unary && unary->isIncrementDecrementOp())
            return negative(unary->getSubExpr());
        if (auto const *cast = dyn_cast<ExplicitCastExpr>(e);
            cast && cast->getType()->isArithmeticType() && cast->getSubExpr()->getType()->isArithmeticType())
            return negative(cast->getSubExpr());
        if (auto const call = standardCall(e); call && (call->name == "min" || call->name == "max")) {
            auto arguments = call->arguments;
            if (auto const *list = listOf(*call))
                arguments.assign(list->inits().begin(), list->inits().end());
            if (arguments.size() > 1 || listOf(*call)) {
                std::optional<Poly> result;
                for (auto const *argument : arguments) {
                    auto const value = argument->getType()->isArithmeticType() ? negative(argument) : std::nullopt;
                    if (call->name == "max" && !value) // it is at least this one
                        return std::nullopt;
                    result = sum(result, value);
                }
                return result;
            }
        }
        QualType const type = e->getType();
        if (!type->isDependentType() && (!type->isArithmeticType() || type->isUnsignedIntegerType()))
            return std::nullopt;
        if (isNeverNegative(e) || firstContainer(e))
            return std::nullopt;
        auto kept = [&] {
            if (depth_ > 0 && !isSelection(e)) { // the variable that it is the value of has a better name
                hasNoName_ = true;
                return Poly::constant(1);
            }
            signs_.addNegated(e);
            return size(e);
        };
        if (isSmallestElement(e) || isComputed(e))
            return kept();
        auto const *ref = dyn_cast<DeclRefExpr>(e);
        if (ref && isa<BindingDecl>(ref->getDecl())) // what it is does not show
            return kept();
        // an iterator moves, but what matters is whether the elements change
        auto const *iterator = isa<UnaryOperator, CXXOperatorCallExpr>(e) ? selectedFrom(e) : nullptr;
        if (iterator && mayHaveLeft(iterator, signs_.changes())) // those of any container
            return kept();
        auto const *container = iterator ? iteratedContainer(iterator, signs_.changes()) : nullptr;
        auto const change = container ? signs_.changeOf(container, true) : signs_.changeOf(e);
        if (change == Signs::Change::other)
            return kept();
        auto const *variable = ref ? dyn_cast<VarDecl>(ref->getDecl()) : nullptr;
        if (!variable || isa<ParmVarDecl>(variable) || !owner(variable) || variable->isCXXForRangeDecl())
            return std::nullopt;
        if (!variable->hasInit())
            return change == Signs::Change::none ? std::nullopt : std::optional(kept());
        auto const *init = initializer(variable);
        if (!init || depth_ > 64)
            return kept();
        if (auto const it = initial_.find(variable); it != initial_.end())
            return it->second;
        ++depth_;
        bool const outer = std::exchange(hasNoName_, false);
        auto result = negative(init);
        --depth_;
        if (std::exchange(hasNoName_, outer) || (result && !result->isSmall()))
            result = kept();
        initial_.insert_or_assign(variable, result);
        return result;
    }

    // The size of `-e` as far as the code shows that it can be positive, up to a constant: at most `hi` for the
    // negative of `lo - hi`, and nothing for that of a parameter `n`.
    std::optional<Poly> negative(Expr const *e) const {
        e = e->IgnoreParenImpCasts();
        std::pair const key{e, depth_ > 0};
        auto it = negatives_.find(key);
        if (it == negatives_.end()) {
            bool const outer = std::exchange(hasNoName_, false);
            auto result = computeNegative(e);
            it = negatives_.insert_or_assign(key, Negative{std::move(result), std::exchange(hasNoName_, outer)}).first;
        }
        hasNoName_ = hasNoName_ || it->second.hasNoName;
        return it->second.size;
    }

    std::optional<Poly> computeNegative(Expr const *e) const {
        if (isConstant(e))
            return std::nullopt;
        if (auto const *value = sameValue(e))
            return negative(value);
        if (auto const *unary = dyn_cast<UnaryOperator>(e); unary && unary->getOpcode() == UO_Minus)
            return size(unary->getSubExpr());
        auto const *bin = arithmetic(e);
        if (!bin)
            return negativeLeaf(e);
        Expr const *lhs = bin->getLHS();
        Expr const *rhs = bin->getRHS();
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
            auto const left = minusLhs ? product(*minusLhs, size(rhs)) : Poly{};
            auto const right = minusRhs ? product(size(lhs), *minusRhs) : Poly{};
            if (!minusLhs && !minusRhs)
                return std::nullopt;
            return left && right ? *left + *right : sizeOf_(Range{SizeKind::plain, e});
        }
        case BO_Div:
            if (isConstant(rhs))
                return isNegativeConstant(rhs) ? size(lhs) : negative(lhs);
            return sum(negative(lhs), negative(rhs) ? std::optional(size(lhs)) : std::nullopt);
        case BO_Rem:
        case BO_Shl:
        case BO_Shr:
            return negative(lhs);
        case BO_And: { // it is only negative if both are
            auto const minusLhs = negative(lhs);
            auto const minusRhs = negative(rhs);
            return minusLhs && minusRhs ? sum(minusLhs, minusRhs) : std::nullopt;
        }
        case BO_Or:
        case BO_Xor:
            return sum(negative(lhs), negative(rhs));
        default: // a comparison or an assignment
            return bin->isAssignmentOp() ? std::optional(size(e)) : std::nullopt;
        }
    }
};

// `isNegated`: it is filled in for a variable that is negated, see Signs::addNegated
export template <class SizeOf>
Poly sizeOfValue(Expr const *e, ASTContext const &ctx, SizeOf const &sizeOf, Signs &signs, bool isNegated = false) {
    ValueSize<SizeOf> const value{ctx, sizeOf, signs};
    return isNegated ? value.sizeOfEither(e) : value.size(e);
}

// how often something is counted up from one of `starts` until it is `end`
export template <class SizeOf>
Poly sizeOfDistance(std::vector<Expr const *> const &starts, Expr const *end, ASTContext const &ctx,
                    SizeOf const &sizeOf, Signs &signs) {
    ValueSize<SizeOf> const value{ctx, sizeOf, signs};
    Poly result = value.size(end);
    for (auto const *start : starts)
        for (auto const &[term, coefficient] : value.distance(start, end).terms)
            result.terms[term] = std::max(result.terms[term], coefficient);
    return result;
}

// whether `record` is a class template of the standard library with one of these names
bool isNamed(CXXRecordDecl const *record, std::initializer_list<StringRef> names) {
    return isa_and_nonnull<ClassTemplateSpecializationDecl>(record) && record->isInStdNamespace() &&
           std::ranges::contains(names, record->getName());
}

// also in a namespace inside `std`, and what libstdc++ has outside of it, such as iterators
export bool isOfLibrary(CXXRecordDecl const *record) {
    DeclContext const *outermost = record;
    while (!outermost->getParent()->isTranslationUnit())
        outermost = outermost->getParent();
    auto const *space = dyn_cast<NamespaceDecl>(outermost);
    return space && (space->isStdNamespace() || space->getName().starts_with("__gnu_"));
}

// whether the pointer `e` is into a view: a text that starts there can go on after the end of it
bool isIntoView(Expr const *e) {
    auto const *container = e->getType()->isPointerType() ? firstContainer(e) : nullptr;
    return container && isNamed(container->getType()->getAsCXXRecordDecl(), {"basic_string_view", "span"});
}

// Whether the standard library defines that an object of its class `made` has the sizes of one of `type`, or smaller
// ones, if a constructor makes it from that. `isHeld`: it is what a pair or an `optional` holds.
bool isMadeAlike(CXXRecordDecl const *made, QualType type, bool isHeld = false) {
    ASTContext const &ctx = made->getASTContext();
    auto const *source = type->getAsCXXRecordDecl();
    auto const areSame = [&](QualType a, QualType b) {
        return ASTContext::hasSameUnqualifiedType(a.getNonReferenceType(), b.getNonReferenceType());
    };
    auto const argument = [](CXXRecordDecl const *record, unsigned i) {
        return cast<ClassTemplateSpecializationDecl>(record)->getTemplateArgs()[i].getAsType();
    };
    // whether what `made` holds is a copy, the same number or pointer, or made alike itself
    auto const holdsAlike = [&](unsigned i, QualType given) {
        QualType const held = argument(made, i).getNonReferenceType();
        auto const *record = held->getAsCXXRecordDecl();
        return areSame(held, given) || (held->isScalarType() && given->isScalarType()) ||
               (record && isMadeAlike(record, given.getNonReferenceType(), true));
    };
    // It only accepts ranges, and shows all of them. If it is held, a class can also have converted itself to it.
    if (isNamed(made, {"span"}))
        return !isHeld || type->isArrayType() || (source && isOfLibrary(source));
    if (isNamed(made, {"optional"}))
        return holdsAlike(0, type) || (isNamed(source, {"optional"}) && holdsAlike(0, argument(source, 0)));
    if (isNamed(made, {"pair"}))
        return isNamed(source, {"pair"}) && holdsAlike(0, argument(source, 0)) && holdsAlike(1, argument(source, 1));
    if (isNamed(made, {"reference_wrapper"})) // of the same object
        return isNamed(source, {"reference_wrapper"}) || areSame(argument(made, 0), type);
    if (isNamed(made, {"shared_ptr", "unique_ptr", "weak_ptr"})) // to the same object
        return isNamed(source, {"shared_ptr", "unique_ptr", "weak_ptr"});
    if (!isOfLibrary(made))
        return false;
    // the elements of a list or a text. A text at a pointer ends inside the array that it is in.
    if (type->isPointerType() || type->isArrayType() ||
        isNamed(source, {"initializer_list", "basic_string", "basic_string_view"}))
        return isContainer(ctx.getCanonicalTagType(made));
    // An iterator from another one, as a `const_iterator`, is at the same place. A reverse one is at the element
    // before.
    auto const isIterator = [&](CXXRecordDecl const *record) {
        return isOfLibrary(record) && !record->lookup(ctx.DeclarationNames.getCXXOperatorName(OO_PlusPlus)).empty();
    };
    return source && isIterator(made) && isIterator(source) &&
           isNamed(made, {"reverse_iterator"}) == isNamed(source, {"reverse_iterator"});
}

// Whether the argument `e` is proven to have the sizes of what it is named after. A copy has, but an object that is
// converted to another class on the way to the parameter can have any size: a matrix that is made from its diagonal.
// `T(x)` and `T{x}` have a name of their own.
export bool keepsSizes(Expr const *e) {
    while (true) {
        e = e->IgnoreImplicit()->IgnoreParenImpCasts();
        if (auto const *cast = dyn_cast<ExplicitCastExpr>(e); cast && !isa<CXXFunctionalCastExpr>(cast)) {
            e = cast->getSubExpr();
        } else if (auto const *construct = dyn_cast<CXXConstructExpr>(e)) {
            bool const isConversion = construct->getNumArgs() > 0 && !isa<CXXTemporaryObjectExpr>(construct) &&
                                      std::ranges::all_of(construct->arguments() | std::views::drop(1),
                                                          [](Expr const *arg) { return isa<CXXDefaultArgExpr>(arg); });
            if (!isConversion)
                return true;
            auto const *constructor = construct->getConstructor();
            e = construct->getArg(0);
            if (!constructor->isCopyOrMoveConstructor() &&
                (isIntoView(e) || !isMadeAlike(constructor->getParent(), e->getType())))
                return false;
        } else if (auto const *call = dyn_cast<CXXMemberCallExpr>(e);
                   call && isa_and_nonnull<CXXConversionDecl>(call->getMethodDecl())) {
            QualType const type = call->getType();
            e = call->getImplicitObjectArgument();
            auto const *source = call->getMethodDecl()->getParent();
            if ((type->isRecordType() || type->isObjectPointerType()) &&
                !isNamed(source, {"reference_wrapper"}) && // to what it refers to
                !(isNamed(source, {"basic_string"}) && isNamed(type->getAsCXXRecordDecl(), {"basic_string_view"})))
                return false;
        } else {
            return !isa<CXXParenListInitExpr>(e); // of a class without constructor
        }
    }
}

// Whether `variable`, which starts with `value`, has the sizes of it. An object that is made from another one can have
// any size: a matrix from its diagonal, or a vector from a number. That can also be if the type is not known yet.
bool keepsSizes(VarDecl const *variable, Expr const *value) {
    auto const &ctx = variable->getASTContext();
    QualType const type = variable->getType().getNonReferenceType().getUnqualifiedType();
    auto const *record = type->getAsCXXRecordDecl();
    if (isa<AutoType>(type.getTypePtr()) || type->isPointerType() || (!type->isDependentType() && !record))
        return true;
    QualType const from = value->getType().getNonReferenceType();
    if (ASTContext::hasSameUnqualifiedType(type, from) || constantSize(value, ctx))
        return true;
    auto const *source = from->getAsCXXRecordDecl();
    if (!record || !source)
        return false;
    if (record->isInStdNamespace() && (record->getName() == "span" || record->getName() == "basic_string_view"))
        return source->isInStdNamespace();
    return source->hasDefinition() && record->hasDefinition() && source->isDerivedFrom(record); // it is a part of it
}

// Whether `e` is converted to a base class, which can have other elements than the object, or to a pointer to one.
export bool isOnlyBase(Expr const *e) {
    auto const recordOf = [](Expr const *object) {
        QualType const type = object->getType().getNonReferenceType();
        return (type->isPointerType() ? type->getPointeeType() : type)->getAsCXXRecordDecl();
    };
    auto const *made = recordOf(e);
    auto const *from = recordOf(withoutCopies(e));
    return made && from && made->hasDefinition() && from->hasDefinition() && !isOfLibrary(from) &&
           from->isDerivedFrom(made);
}

// What is known about copies of a type, and the types that were asked about.
class Copies {
  public:
    // Whether a constant copy of something of this type is proven to have the same sizes, and to keep them. What a
    // pointer leads to is the same object as before.
    bool areFixed(QualType type) {
        type = type.getCanonicalType();
        if (auto const *array = type->getAsArrayTypeUnsafe())
            return areFixed(array->getElementType());
        auto const *record = type->getAsCXXRecordDecl();
        if (!record || !seen_.insert(record).second)
            return true; // a type that is not known yet makes the result incomplete
        if (!record->hasDefinition())
            return type->isDependentType();
        bool const isLibrary = isOfLibrary(record);
        auto const *special = dyn_cast<ClassTemplateSpecializationDecl>(record);
        auto const isFixedElement = [&](QualType element) { return areFixed(element); };
        if (isLibrary && special && ownsElements(record)) // whatever it is made of
            return areElements(special, isFixedElement);
        if (record->isPolymorphic()) // what is copied can be of a derived class, for which another `size()` runs
            return false;
        bool const hasOwnCopy = std::ranges::any_of(record->ctors(), [&](CXXConstructorDecl const *constructor) {
            return constructor->isUserProvided() &&
                   (constructor->isCopyConstructor() || (!isLibrary && constructor->isMoveConstructor()));
        });
        if (hasOwnCopy && !isLibrary) // it can do anything
            return false;
        if (hasOwnCopy && special && !areElements(special, isFixedElement))
            return false; // it can copy what it keeps behind a pointer
        auto const isFixedBase = [&](CXXBaseSpecifier const &base) { return areFixed(base.getType()); };
        auto const isFixedField = [&](FieldDecl const *field) {
            return !field->isMutable() && areFixed(field->getType());
        };
        return std::ranges::all_of(record->bases(), isFixedBase) && std::ranges::all_of(record->fields(), isFixedField);
    }

  private:
    std::set<CXXRecordDecl const *> seen_;
};

// whether `variable`, which starts with `init`, is a reference to a temporary object that only exists for it
bool keepsTemporary(VarDecl const *variable, Stmt const *init) {
    auto const *made = dyn_cast<MaterializeTemporaryExpr>(init);
    return (made && made->getExtendingDecl() == variable) ||
           std::ranges::any_of(init->children(),
                               [&](Stmt const *child) { return child && keepsTemporary(variable, child); });
}

// What the local variable `variable` stands for wherever it is used, with the same value and the same sizes: its
// initializer, or null if that is not proven. What the initializer depends on may still change. Who asks can leave out
// more names, but must not replace others. For iterators, see iteratedContainer.
// If `isOnlyCount`, only the number of elements of the variable itself has to be the same, not sizes in its elements.
export Expr const *fixedValue(VarDecl const *variable, Changes &changes, bool isOnlyCount = false) {
    auto const *init = initialValue(variable);
    auto const *body = bodyAround(variable);
    if (isa<ParmVarDecl>(variable) || variable->isCXXForRangeDecl() || !init || !body)
        return nullptr;
    QualType const type = variable->getType().getNonReferenceType();
    auto const staysAsMade = [&] {
        if (type.isConstQualified()) {
            auto const *record = type->getAsCXXRecordDecl();
            bool const isContainer = record && isOfLibrary(record) && ownsElements(record);
            return (isOnlyCount && isContainer) || Copies{}.areFixed(type);
        }
        // nothing sees all code that can change a `static` variable, such as a class in the function
        return variable->hasLocalStorage() && (type->isIntegralOrEnumerationType() || type->isPointerType()) &&
               !changes.mayChange(Place{.variable = variable}, body, body);
    };
    auto const isKnownToCompiler = [&] {
        return !type->isDependentType() && !init->isValueDependent() && variable->evaluateValue();
    };
    bool const isOtherName =
        variable->getType()->isReferenceType() && !keepsTemporary(variable, init) && !changes.isCopied(body, variable);
    if (!isOtherName && !staysAsMade())
        return nullptr;
    if (!variable->hasLocalStorage() && !isKnownToCompiler()) // it can have the value of an earlier call
        return nullptr;
    auto const *value = withoutCopies(init);
    return keepsSizes(init) && !isOnlyBase(init) && keepsSizes(variable, value) ? value : nullptr;
}

} // namespace csa
