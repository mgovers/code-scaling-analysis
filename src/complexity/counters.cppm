// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Whether a loop counts up to something. What a variable is compared with says how often a loop runs only if every
// iteration moves that variable towards it, from a start that is not beyond it. Nothing is assumed about other loops.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <utility>
#include <vector>

export module csa.counters;

import csa.symbols;
import csa.changes;
import csa.ranges;

using namespace clang;

namespace csa {

// A loop that ends when `counter` reaches `bound`, at the latest.
export struct Count {
    VarDecl const *counter;
    Expr const *bound;
    std::vector<Expr const *> starts = {}; // what the counter can start at; without any, it is like a parameter
    Expr const *container = nullptr;       // if the counter is an iterator that goes to the end of this one
    Expr const *firstPlace = nullptr;      // where the counter starts, if it is a pointer and that is known
    bool isKeptWithin = false;             // whether the counter is at most `bound`, or one more, in all of the body
};

// the parts of a loop
export struct LoopParts {
    Stmt const *init = nullptr;
    Expr const *cond = nullptr;
    Expr const *inc = nullptr;
    Stmt const *body = nullptr;

    std::vector<Stmt const *> repeated() const { return {cond, inc, body}; }
};

namespace {

Stmt const *withoutWrappers(Stmt const *s) {
    while (true) {
        if (auto const *paren = dyn_cast_or_null<ParenExpr>(s))
            s = paren->getSubExpr();
        else if (auto const *full = dyn_cast_or_null<FullExpr>(s))
            s = full->getSubExpr();
        else
            return s;
    }
}

VarDecl const *variableOf(Expr const *e) {
    auto const *ref = dyn_cast<DeclRefExpr>(e->IgnoreParens());
    return ref ? dyn_cast<VarDecl>(ref->getDecl()) : nullptr;
}

// the value of an integer constant, if it is known and not so large that it stands for something else (`npos`)
std::optional<std::int64_t> constantValue(Expr const *e, ASTContext const &ctx) {
    if (e->isValueDependent())
        return std::nullopt;
    auto const value = e->getIntegerConstantExpr(ctx);
    if (!value)
        return fixedNumber(e, ctx);
    return value->isRepresentableByInt64() ? std::optional(value->getExtValue()) : std::nullopt;
}

bool mentions(Stmt const *s, ValueDecl const *variable) {
    if (auto const *ref = dyn_cast_or_null<DeclRefExpr>(s))
        return ref->getDecl() == variable;
    return s && std::ranges::any_of(s->children(), [&](Stmt const *child) { return mentions(child, variable); });
}

// an operator, whether it is built in or not
struct Operation {
    OverloadedOperatorKind kind;
    Expr const *lhs;
    Expr const *rhs; // or null
};
std::optional<Operation> operation(Stmt const *s) {
    if (auto const *unary = dyn_cast<UnaryOperator>(s))
        return Operation{UnaryOperator::getOverloadedOperator(unary->getOpcode()), unary->getSubExpr(), nullptr};
    if (auto const *binary = dyn_cast<BinaryOperator>(s))
        return Operation{BinaryOperator::getOverloadedOperator(binary->getOpcode()), binary->getLHS(),
                         binary->getRHS()};
    if (auto const *call = dyn_cast<CXXOperatorCallExpr>(s);
        call && call->getNumArgs() > 0 && call->getOperator() != OO_Call)
        return Operation{call->getOperator(), call->getArg(0), call->getNumArgs() > 1 ? call->getArg(1) : nullptr};
    return std::nullopt;
}
bool isIncrement(Operation const &op) { return op.kind == OO_PlusPlus; }
bool isAssignment(Operation const &op) {
    return op.rhs && (op.kind == OO_Equal || CXXOperatorCallExpr::isAssignmentOp(op.kind));
}

enum class Direction { up, down };

// Every way in which a statement uses a variable: how it counts in one direction, what else is assigned to it, and
// whether that is all that happens to it.
class Moves {
  public:
    struct Step {
        Stmt const *where;
        Expr const *size; // or null for one
    };

    Moves(VarDecl const *variable, ASTContext const &ctx, Direction direction = Direction::up, int depth = 0)
        : variable_(variable), ctx_(ctx), direction_(direction), depth_(depth) {}

    void add(Stmt const *s) {
        s = withoutWrappers(s);
        if (!s || isa<UnaryExprOrTypeTraitExpr, CXXNoexceptExpr>(s)) // not evaluated
            return;
        if (auto const *ref = dyn_cast<DeclRefExpr>(s)) {
            if (ref->getDecl() == variable_)
                isKnown_ = isKnown_ && isRead(ref);
            return;
        }
        if (auto const op = operation(s); op && variableOf(op->lhs) == variable_ && addChange(cast<Expr>(s), *op))
            return;
        parents_.push_back(s);
        if (auto const *lambda = dyn_cast<LambdaExpr>(s)) {
            for (auto const &capture : lambda->captures()) // another name for it
                if (auto const *own =
                        capture.capturesVariable() ? dyn_cast<VarDecl>(capture.getCapturedVar()) : nullptr;
                    own && own->isInitCapture() && own->getType()->isReferenceType() &&
                    mentions(own->getInit(), variable_))
                    isKnown_ = false;
            for (auto const *init : lambda->capture_inits())
                add(init);
            // when it is called is not known
            auto const changes = steps_.size() + assigned_.size();
            add(lambda->getBody());
            isKnown_ = isKnown_ && steps_.size() + assigned_.size() == changes;
        } else {
            for (auto const *child : s->children())
                add(child);
        }
        parents_.pop_back();
    }

    // whether nothing else can happen to the variable
    bool isKnown() const { return isKnown_; }
    std::vector<Step> const &steps() const { return steps_; }
    std::vector<Expr const *> const &assigned() const { return assigned_; }

  private:
    VarDecl const *variable_;
    ASTContext const &ctx_;
    Direction direction_;
    int depth_; // of the functions that it is passed to
    std::vector<Stmt const *> parents_;
    bool isKnown_ = true;
    std::vector<Step> steps_;
    std::vector<Expr const *> assigned_;

    // `++i`, `i += 2`, `i = i + 2` and `i = n`, or the same with a minus if it counts down
    bool addChange(Expr const *e, Operation const &op) {
        bool const isUp = direction_ == Direction::up;
        if (op.kind == (isUp ? OO_PlusPlus : OO_MinusMinus)) {
            steps_.push_back({e, nullptr});
        } else if (op.kind == (isUp ? OO_PlusEqual : OO_MinusEqual)) {
            steps_.push_back({e, op.rhs});
            add(op.rhs);
        } else if (op.kind == OO_Equal) {
            if (auto const *step = addedTo(op.rhs))
                steps_.push_back({e, step});
            else
                assigned_.push_back(op.rhs);
            add(op.rhs);
        } else {
            return false;
        }
        isKnown_ = isKnown_ && isRead(e);
        return true;
    }

    // `2` in `i + 2` and `2 + i`, or in `i - 2`
    Expr const *addedTo(Expr const *e) const {
        auto const *sum = dyn_cast<BinaryOperator>(e->IgnoreParenImpCasts());
        bool const isUp = direction_ == Direction::up;
        if (!sum || sum->getOpcode() != (isUp ? BO_Add : BO_Sub))
            return nullptr;
        if (variableOf(sum->getLHS()->IgnoreParenImpCasts()) == variable_)
            return sum->getRHS();
        return isUp && variableOf(sum->getRHS()->IgnoreParenImpCasts()) == variable_ ? sum->getLHS() : nullptr;
    }

    // Whether what is around `e`, which refers to the variable, only reads it. What is not recognized may change it.
    bool isRead(Expr const *e) const {
        for (std::size_t i = parents_.size();; --i) {
            if (!e->isGLValue() || e->getType().isConstQualified() || i == 0)
                return true;
            Stmt const *parent = parents_[i - 1];
            if (auto const *decls = dyn_cast<DeclStmt>(parent)) // a reference to it, or a template
                return std::ranges::none_of(decls->decls(), [](Decl const *decl) {
                    auto const *variable = dyn_cast<ValueDecl>(decl);
                    return variable && variable->getType()->isReferenceType();
                });
            auto const *outer = dyn_cast<Expr>(parent);
            if (!outer || isa<LambdaExpr>(outer)) // capturing it is not a use of it
                return true;
            if (auto const *cast = dyn_cast<ImplicitCastExpr>(outer); cast && cast->getCastKind() == CK_LValueToRValue)
                return true;
            if (outer->isInstantiationDependent()) // what this does is not known, but then neither is what it costs
                return !isa<UnaryOperator>(outer) || cast<UnaryOperator>(outer)->getOpcode() != UO_AddrOf;
            if (auto const *comma = dyn_cast<BinaryOperator>(outer)) {
                if (comma->getOpcode() != BO_Comma)
                    return false;
                if (withoutWrappers(comma->getLHS()) == withoutWrappers(e))
                    return true;
            } else if (auto const *call = dyn_cast<CallExpr>(outer)) {
                if (movedFrom(call))
                    return e->getType()->isArithmeticType();
                return isReadBy(call, e);
            } else if (!isa<ConditionalOperator, ImplicitCastExpr>(outer)) {
                return false;
            }
            e = outer;
        }
    }

    bool isReadBy(CallExpr const *call, Expr const *e) const {
        auto const *op = dyn_cast<CXXOperatorCallExpr>(call);
        if (op && withoutWrappers(op->getArg(0)) == e)
            return llvm::is_contained({OO_Star, OO_Arrow, OO_Subscript, OO_Plus, OO_Minus}, op->getOperator());
        auto const *callee = call->getDirectCallee();
        if (!callee)
            return false;
        // the arguments of these are only copied into something new
        if (callee->isInStdNamespace() && callee->getIdentifier() &&
            llvm::is_contained({"emplace", "emplace_back", "emplace_front", "try_emplace", "make_pair", "make_tuple",
                                "make_unique", "make_shared"},
                               callee->getName()))
            return e->getType()->isArithmeticType();
        FunctionDecl const *def = nullptr;
        if (depth_ > 4 || !callee->hasBody(def))
            return false;
        // the object of `f(i)` is an argument, but not a parameter
        unsigned const first = op && isa<CXXMethodDecl>(callee) && !cast<CXXMethodDecl>(callee)->isStatic() ? 1 : 0;
        for (unsigned i = first; i < call->getNumArgs(); ++i) {
            if (withoutWrappers(call->getArg(i)) != e)
                continue;
            if (i - first >= def->getNumParams())
                return false;
            Moves inside{def->getParamDecl(i - first), ctx_, direction_, depth_ + 1};
            inside.add(def->getBody());
            return inside.isKnown() && inside.steps().empty() && inside.assigned().empty();
        }
        return false;
    }
};

// Members, and functions of the same name, of the standard library that never make a container larger. Those that
// change the order of a list are not here: an iterator can then have more elements in front of it.
constexpr auto neverEnlarge = std::to_array<StringRef>(
    {"begin",     "end",      "rbegin",        "rend",          "data",          "at",        "front",
     "back",      "top",      "value",         "find",          "erase",         "extract",   "clear",
     "pop",       "pop_back", "lower_bound",   "upper_bound",   "equal_range",   "pop_front", "remove",
     "remove_if", "unique",   "reserve",       "size",          "ssize",         "empty",     "cbegin",
     "cend",      "fill",     "remove_prefix", "remove_suffix", "shrink_to_fit", "erase_if",  "flip"});

// functions of the standard library that only read what they are given
constexpr auto onlyRead = std::to_array<StringRef>({"print", "println", "format", "format_to", "format_to_n",
                                                    "formatted_size", "make_format_args", "make_wformat_args"});

bool isInStdRanges(Decl const *decl) {
    for (auto const *dc = decl->getDeclContext(); dc; dc = dc->getParent())
        if (auto const *space = dyn_cast<NamespaceDecl>(dc);
            space && space->getName() == "ranges" && space->getParent()->isStdNamespace())
            return true;
    return false;
}

// Whether `call` calls a function of the standard library that never makes larger what it is given. What is in
// `std::ranges` gets a range of any type, and changes at most its elements. The exceptions there are functions for
// objects, which can be containers.
bool neverEnlarges(CallExpr const *call) {
    auto const *callee = call->getDirectCallee();
    if (auto const *method = isa<CXXMemberCallExpr>(call) ? dyn_cast_or_null<CXXMethodDecl>(callee) : nullptr)
        return method->getParent()->isInStdNamespace() && method->getIdentifier() &&
               llvm::is_contained(neverEnlarge, method->getName());
    auto const standard = standardCall(call);
    if (!standard || !callee)
        return false;
    if (isInStdRanges(callee))
        return !llvm::is_contained({"swap", "construct_at"}, standard->name);
    return llvm::is_contained(neverEnlarge, standard->name) || llvm::is_contained(onlyRead, standard->name);
}

// whether the function that has this parameter can change what it is given
bool canChange(ParmVarDecl const *parameter) {
    QualType const type = parameter->getType();
    return type->isLValueReferenceType() && !type.getNonReferenceType().isConstQualified();
}

// Whether argument `i` is only passed on, as by `std::make_unique`: what other code does with it is not followed.
bool isForwarded(FunctionDecl const *callee, unsigned i) {
    auto const *made = callee->getPrimaryTemplate();
    auto const *pattern = made ? made->getTemplatedDecl() : nullptr;
    if (!pattern || pattern->getNumParams() == 0)
        return false;
    QualType type = pattern->getParamDecl(std::min(i, pattern->getNumParams() - 1))->getType();
    if (auto const *pack = type->getAs<PackExpansionType>()) // one parameter there
        type = pack->getPattern();
    return type->isRValueReferenceType();
}

// whether the size of an object of this class is a part of its type
bool hasFixedSize(CXXRecordDecl const *record) {
    return record && record->isInStdNamespace() && record->getIdentifier() &&
           llvm::is_contained({"array", "bitset"}, record->getName());
}

// Whether calling `method` may make its object larger. What a member of another class does is only guessed from its
// name.
bool mayEnlarge(CXXMethodDecl const *method) {
    auto const *identifier = method->getIdentifier();
    if (identifier && identifier->getName() == "swap" && !hasFixedSize(method->getParent())) // or two of its elements
        return std::ranges::any_of(method->parameters(), [](ParmVarDecl const *parameter) {
            return canChange(parameter) && parameter->getType().getNonReferenceType()->isRecordType();
        });
    if (!isOfLibrary(method->getParent()))
        return identifier &&
               llvm::is_contained({"push_back", "push_front", "push", "emplace_back", "emplace_front", "emplace",
                                   "try_emplace", "insert", "insert_or_assign", "append", "assign", "resize"},
                                  identifier->getName());
    if (method->isConst() || method->isStatic() || hasFixedSize(method->getParent()))
        return false;
    if (method->getOverloadedOperator() == OO_Subscript) // that of a map adds what it does not find
        return !llvm::is_contained({"vector", "basic_string", "deque", "span", "valarray"},
                                   method->getParent()->getName());
    if (llvm::is_contained({OO_Star, OO_Arrow}, method->getOverloadedOperator()))
        return false;
    return !identifier || !llvm::is_contained(neverEnlarge, identifier->getName());
}

// what a loop changes other than its counter, as far as it is written in the loop itself
class Changed {
  public:
    Changed(std::vector<Stmt const *> const &parts, Symbols const &symbols) : symbols_(symbols) {
        for (auto const *part : parts)
            add(part);
    }

    // whether `e` may have another value in each iteration; it may become smaller if `orLess`
    bool contains(Stmt const *e, bool orLess) const {
        if (!e)
            return false;
        if (auto const *trait = dyn_cast<UnaryExprOrTypeTraitExpr>(e);
            trait && !trait->getTypeOfArgument()->isVariablyModifiedType()) // the size of a type stays the same
            return false;
        if (auto const *ref = dyn_cast<DeclRefExpr>(e); ref && declared_.contains(ref->getDecl()))
            return true;
        if (isa<DeclRefExpr, MemberExpr, CXXDependentScopeMemberExpr, ArraySubscriptExpr, CXXOperatorCallExpr>(e) ||
            (isa<UnaryOperator>(e) && cast<UnaryOperator>(e)->getOpcode() == UO_Deref)) {
            std::string const text = symbols_.print(e);
            if (changed_.contains(text) || pointers_.contains(text) || (!orLess && decreased_.contains(text)))
                return true;
        }
        return std::ranges::any_of(e->children(), [&](Stmt const *child) { return contains(child, orLess); });
    }

    // whether the loop may have another end if it goes to `bound`
    bool moves(Expr const *bound) const {
        Expr const *place = bound->IgnoreParenImpCasts();
        if (isa<DeclRefExpr>(place) && pointers_.contains(symbols_.print(place)))
            return declared_.contains(cast<DeclRefExpr>(place)->getDecl()) ||
                   changed_.contains(symbols_.print(place)); // a pointer stays where it is if what is there changes
        return contains(bound, true);
    }

    // Whether elements are added to `container`, or something is assigned to it. Which one it is was decided before the
    // loop: `i` may change in a loop over `rows[i]`.
    bool grows(Expr const *container) const {
        std::string const name = symbols_.print(container->IgnoreParenImpCasts());
        return changed_.contains(name) || pointers_.contains(name);
    }

  private:
    Symbols const &symbols_;
    std::set<ValueDecl const *> declared_;
    std::set<std::string> changed_;
    std::set<std::string> decreased_;
    std::set<std::string> pointers_; // to what may be made larger

    // `p->swap(v)` and `std::swap(*p, v)` change both `*p` and what is reached with `p->`, but not `p`
    void enlarge(Expr const *container) {
        container = container->IgnoreParenImpCasts();
        if (!container->getType()->isPointerType())
            changed_.insert(symbols_.print(container));
        auto const op = operation(container);
        if (op && !op->rhs && llvm::is_contained({OO_Star, OO_Arrow}, op->kind))
            container = op->lhs->IgnoreParenImpCasts();
        else if (!container->getType()->isPointerType())
            return;
        std::string const pointer = symbols_.print(container);
        pointers_.insert(pointer);
        changed_.insert("*" + pointer);
    }

    // A function of the standard library can add elements to every container that it can change. `callee` is null if it
    // is not known.
    void enlargeArguments(StandardCall const &call, FunctionDecl const *callee) {
        if (!callee || llvm::is_contained({"ref", "addressof"}, call.name)) // another name for it is not followed
            return;
        bool const isSwap = call.name == "swap"; // also of what holds or points to a container
        for (unsigned i = 0; i < std::min<std::size_t>(callee->getNumParams(), call.arguments.size()); ++i) {
            auto const *parameter = callee->getParamDecl(i);
            QualType const type = parameter->getType().getNonReferenceType();
            if (!canChange(parameter) || hasFixedSize(type->getAsCXXRecordDecl()))
                continue;
            if (!isSwap && (!isContainer(type) || isForwarded(callee, i)))
                continue;
            if (isSwap && type->isPointerType()) // it points to something else then
                changed_.insert(symbols_.print(call.arguments[i]->IgnoreParenImpCasts()));
            enlarge(call.arguments[i]);
        }
    }

    void add(Stmt const *s) {
        if (!s)
            return;
        if (auto const *decls = dyn_cast<DeclStmt>(s)) {
            for (auto const *decl : decls->decls())
                if (auto const *variable = dyn_cast<ValueDecl>(decl))
                    declared_.insert(variable);
        } else if (auto const op = operation(s)) {
            bool const isLess = op->kind == OO_MinusMinus || op->kind == OO_MinusEqual || op->kind == OO_SlashEqual ||
                                op->kind == OO_GreaterGreaterEqual;
            if (isLess || isIncrement(*op) || isAssignment(*op))
                (isLess ? decreased_ : changed_).insert(symbols_.print(op->lhs->IgnoreParens()));
            auto const *call = dyn_cast<CXXOperatorCallExpr>(s);
            auto const *method = call ? dyn_cast_or_null<CXXMethodDecl>(call->getDirectCallee()) : nullptr;
            if (method && !isLess && mayEnlarge(method))
                enlarge(op->lhs);
        } else if (auto const *call = dyn_cast<CXXMemberCallExpr>(s)) {
            auto const *method = call->getMethodDecl();
            if (method && mayEnlarge(method)) {
                enlarge(call->getImplicitObjectArgument());
                if (method->getIdentifier() && method->getName() == "swap")
                    for (auto const &[parameter, other] : std::views::zip(method->parameters(), call->arguments()))
                        if (canChange(parameter))
                            enlarge(other);
            }
        } else if (auto const *e = dyn_cast<Expr>(s)) {
            if (auto const standard = standardCall(e); standard && !movedFrom(e) && !neverEnlarges(cast<CallExpr>(e)))
                enlargeArguments(*standard, cast<CallExpr>(e)->getDirectCallee());
        }
        if (auto const *lambda = dyn_cast<LambdaExpr>(s))
            return add(lambda->getBody());
        for (auto const *child : s->children())
            add(child);
    }
};

// Whether adding an element to this container makes its iterators invalid. Then a loop to an iterator from before
// cannot add any. The end of a list, on the other hand, stays the end.
bool losesEnd(Expr const *container) {
    auto const *record = container->getType().getNonReferenceType()->getAsCXXRecordDecl();
    return container->getType()->isArrayType() ||
           (record && record->isInStdNamespace() && record->getIdentifier() &&
            llvm::is_contained({"vector", "basic_string", "array", "deque", "span", "basic_string_view"},
                               record->getName()));
}

// Whether a loop may add elements to a container: it does anything with it, or with what it is a part of, other than
// reading it. Other names for it are not followed.
class MayGrow {
  public:
    MayGrow(Expr const *container, Symbols const &symbols) : symbols_(symbols) {
        for (Expr const *e = container->IgnoreParenImpCasts(); e;) {
            names_.insert(symbols_.print(e));
            if (e->getType()->isPointerType())
                names_.insert("*" + symbols_.print(e));
            auto const *member = dyn_cast<MemberExpr>(e);
            auto const *unary = dyn_cast<UnaryOperator>(e);
            if (member)
                e = member->getBase()->IgnoreParenImpCasts();
            else
                e = unary && unary->getOpcode() == UO_Deref ? unary->getSubExpr()->IgnoreParenImpCasts() : nullptr;
            if (e && isa<CXXThisExpr>(e)) {
                isOwnMember_ = true;
                break;
            }
        }
    }

    bool in(std::vector<Stmt const *> const &parts) const {
        return std::ranges::any_of(parts, [&](Stmt const *part) { return in(part); });
    }

  private:
    Symbols const &symbols_;
    std::set<std::string> names_;
    bool isOwnMember_ = false; // of the object that `this` points to

    bool isPart(Expr const *e) const {
        e = e->IgnoreParenImpCasts();
        return isa<CXXThisExpr>(e) ? isOwnMember_
                                   : isa<DeclRefExpr, MemberExpr, UnaryOperator, ArraySubscriptExpr>(e) &&
                                         names_.contains(symbols_.print(e));
    }

    // whether nothing can be added through an expression of this type
    static bool isReadOnly(QualType type) {
        return (type->isPointerType() ? type->getPointeeType() : type).isConstQualified();
    }

    // What is given as a constant is taken as only read if it is converted to one for the call, or if the function is a
    // constant or static member. In other cases it can have been a constant before, which says less: a constant object
    // can hold a pointer or reference to the container.
    bool inCall(CallExpr const *call) const {
        auto const *callee = call->getDirectCallee();
        auto const *method = dyn_cast_or_null<CXXMethodDecl>(callee);
        bool const isKept = neverEnlarges(call);
        bool const isOnlyForReading = method && (method->isConst() || method->isStatic());
        auto const *member = method ? dyn_cast<MemberExpr>(call->getCallee()->IgnoreParens()) : nullptr;
        auto const mayGrowIn = [&](Expr const *object) {
            return isPart(object) ? !isKept && !isOnlyForReading : in(object);
        };
        if (member ? !method->isStatic() && mayGrowIn(member->getBase()) : in(call->getCallee()))
            return true;
        // the object of an operator is its first argument, but not a parameter
        unsigned const first =
            isa<CXXOperatorCallExpr>(call) && method && !method->isExplicitObjectMemberFunction() ? 1 : 0;
        for (unsigned i = 0; i < call->getNumArgs(); ++i) {
            auto const *argument = call->getArg(i);
            if (i < first || !isPart(argument)) {
                if (mayGrowIn(argument))
                    return true;
                continue;
            }
            // in a template, Clang has not converted the arguments yet
            bool const isParameter = callee && i - first < callee->getNumParams();
            bool const isConstant =
                isReadOnly(argument->getType()) ||
                (isParameter && isReadOnly(callee->getParamDecl(i - first)->getType().getNonReferenceType()));
            if (!isKept && !(isConstant && (isOnlyForReading || isa<ImplicitCastExpr>(argument))))
                return true;
        }
        return false;
    }

    bool in(Stmt const *s) const {
        if (!s)
            return false;
        if (auto const *cast = dyn_cast<ImplicitCastExpr>(s)) { // read, or passed as a constant
            bool const isRead = cast->getCastKind() == CK_LValueToRValue || isReadOnly(cast->getType());
            if (isRead && isPart(cast->getSubExpr()))
                return false;
        } else if (auto const *member = dyn_cast<MemberExpr>(s);
                   member && !isa<CXXMethodDecl>(member->getMemberDecl())) {
            if (!isPart(member) && isPart(member->getBase())) // another part of the same object
                return false;
        } else if (auto const *call = dyn_cast<CallExpr>(s)) {
            return inCall(call);
        } else if (auto const *range = dyn_cast<CXXForRangeStmt>(s)) {
            return (!isPart(range->getRangeInit()) && in(range->getRangeInit())) || in(range->getBody());
        }
        if (auto const *e = dyn_cast<Expr>(s); e && isPart(e))
            return true;
        if (auto const *lambda = dyn_cast<LambdaExpr>(s))
            return in(lambda->getBody());
        return std::ranges::any_of(s->children(), [&](Stmt const *child) { return in(child); });
    }
};

// The ways through a statement that do not pass one of the steps of a counter.
class Progress {
  public:
    explicit Progress(std::vector<Moves::Step> const &steps) {
        for (auto const &step : steps)
            steps_.insert(step.where);
    }

    // whether every iteration of a loop that goes on passes a step
    bool isMade(LoopParts const &loop) const {
        if (isPassed(loop.cond, true) || isPassed(loop.inc))
            return true;
        Way const way = through(loop.body);
        return !way.falls && !way.continues;
    }

  private:
    struct Way {
        bool falls = true;      // to the statement after it
        bool continues = false; // with the next iteration
        Way operator||(Way const &other) const { return {falls || other.falls, continues || other.continues}; }
    };
    std::set<Stmt const *> steps_;

    // whether evaluating `e` passes a step; `isTrue`: if the result is true
    bool isPassed(Stmt const *e, bool isTrue = false) const {
        e = withoutWrappers(e);
        if (!e || isa<LambdaExpr, UnaryExprOrTypeTraitExpr, CXXNoexceptExpr>(e))
            return false;
        if (steps_.contains(e))
            return true;
        if (auto const *binary = dyn_cast<BinaryOperator>(e); binary && binary->isLogicalOp()) {
            bool const both = isTrue && binary->getOpcode() == BO_LAnd;
            return isPassed(binary->getLHS(), both) || (both && isPassed(binary->getRHS(), true));
        }
        if (auto const *conditional = dyn_cast<AbstractConditionalOperator>(e))
            return isPassed(conditional->getCond());
        return std::ranges::any_of(e->children(), [&](Stmt const *child) { return isPassed(child); });
    }

    static bool jumps(Stmt const *s, bool isInLoop = false) {
        if (!s || isa<LambdaExpr>(s))
            return false;
        if (isa<GotoStmt, IndirectGotoStmt>(s) || (isa<ContinueStmt>(s) && !isInLoop))
            return true;
        bool const isLoop = isa<ForStmt, CXXForRangeStmt, WhileStmt, DoStmt>(s);
        return std::ranges::any_of(s->children(), [&](Stmt const *child) { return jumps(child, isInLoop || isLoop); });
    }

    Way through(Stmt const *s) const {
        s = withoutWrappers(s);
        if (!s)
            return {};
        if (isa<ReturnStmt, BreakStmt, CXXThrowExpr, CoreturnStmt>(s))
            return {.falls = false};
        if (isa<ContinueStmt, GotoStmt, IndirectGotoStmt>(s))
            return {.falls = false, .continues = true};
        if (auto const *block = dyn_cast<CompoundStmt>(s)) {
            Way way;
            for (auto const *child : block->body()) {
                if (!way.falls)
                    break;
                Way const next = through(child);
                way = {next.falls, way.continues || next.continues};
            }
            return way;
        }
        if (auto const *label = dyn_cast<LabelStmt>(s))
            return through(label->getSubStmt());
        if (auto const *attributed = dyn_cast<AttributedStmt>(s))
            return through(attributed->getSubStmt());
        if (auto const *branch = dyn_cast<IfStmt>(s)) {
            if (isPassed(branch->getInit()) || isPassed(branch->getConditionVariableDeclStmt()) ||
                isPassed(branch->getCond()))
                return {.falls = false};
            return through(branch->getThen()) || through(branch->getElse());
        }
        if (auto const *attempt = dyn_cast<CXXTryStmt>(s)) {
            Way way = through(attempt->getTryBlock());
            for (unsigned i = 0; i < attempt->getNumHandlers(); ++i)
                way = way || through(attempt->getHandler(i)->getHandlerBlock());
            return way;
        }
        if (isa<SwitchStmt, ForStmt, CXXForRangeStmt, WhileStmt, DoStmt>(s)) // it can run zero times
            return {.continues = jumps(s)};
        return {.falls = !isPassed(s)};
    }

  public:
    static bool leavesIteration(Stmt const *s) { return jumps(s); }
};

struct Comparison {
    BinaryOperatorKind op;
    Expr const *lhs;
    Expr const *rhs;
};

// Adds the comparisons that all have to be true for `e` to be true, or false if `isNegated`.
void addComparisons(Expr const *e, bool isNegated, std::vector<Comparison> &result) {
    if (!e)
        return;
    e = cast<Expr>(withoutWrappers(e))->IgnoreParenImpCasts();
    if (auto const *unary = dyn_cast<UnaryOperator>(e); unary && unary->getOpcode() == UO_LNot)
        return addComparisons(unary->getSubExpr(), !isNegated, result);
    std::optional<Comparison> comparison;
    if (auto const *binary = dyn_cast<BinaryOperator>(e)) {
        if (binary->getOpcode() == (isNegated ? BO_LOr : BO_LAnd)) {
            addComparisons(binary->getLHS(), isNegated, result);
            addComparisons(binary->getRHS(), isNegated, result);
        }
        comparison = {binary->getOpcode(), binary->getLHS(), binary->getRHS()};
    } else if (auto const *rewritten = dyn_cast<CXXRewrittenBinaryOperator>(e)) {
        auto const form = rewritten->getDecomposedForm();
        comparison = {form.Opcode, form.LHS, form.RHS};
    } else if (auto const *call = dyn_cast<CXXOperatorCallExpr>(e); call && call->isInfixBinaryOp()) {
        comparison = {BinaryOperator::getOverloadedOpcode(call->getOperator()), call->getArg(0), call->getArg(1)};
    }
    if (!comparison || !BinaryOperator::isComparisonOp(comparison->op) || comparison->op == BO_Cmp)
        return;
    if (isNegated)
        comparison->op = BinaryOperator::negateComparisonOp(comparison->op);
    result.push_back(*comparison);
}

// whether `s` always ends the loop
bool leaves(Stmt const *s) {
    if (Progress::leavesIteration(s)) // it can go on with the next one instead
        return false;
    auto const *block = dyn_cast_or_null<CompoundStmt>(s);
    if (block)
        s = block->body_empty() ? nullptr : block->body_back();
    return isa_and_nonnull<ReturnStmt, BreakStmt, CXXThrowExpr>(withoutWrappers(s));
}

// what has to be true for another iteration, in the order in which it is written
std::vector<Comparison> comparisons(LoopParts const &loop) {
    std::vector<Comparison> result;
    addComparisons(loop.cond, false, result);
    std::vector<Stmt const *> statements{loop.body};
    if (auto const *block = dyn_cast_or_null<CompoundStmt>(loop.body))
        statements.assign(block->body_begin(), block->body_end());
    for (auto const *s : statements) {
        if (auto const *branch = dyn_cast_or_null<IfStmt>(s)) {
            if (leaves(branch->getThen()))
                addComparisons(branch->getCond(), true, result);
            else if (leaves(branch->getElse()))
                addComparisons(branch->getCond(), false, result);
        }
        if (Progress::leavesIteration(s)) // the rest is not reached in every iteration
            break;
    }
    return result;
}

// `i` in `i`, `i++`, `i + 1` and `static_cast<long>(i)`
VarDecl const *counterIn(Expr const *e) {
    while (true) {
        e = e->IgnoreParenImpCasts();
        if (auto const *cast = dyn_cast<ExplicitCastExpr>(e); cast && cast->getType()->isIntegerType())
            e = cast->getSubExpr();
        else if (auto const op = operation(e); op && isIncrement(*op))
            e = op->lhs;
        else if (auto const *sum = dyn_cast<BinaryOperator>(e);
                 sum && sum->isAdditiveOp() && isa<IntegerLiteral>(sum->getRHS()->IgnoreParenImpCasts()))
            e = sum->getLHS();
        else
            return variableOf(e);
    }
}

// whether only this function can change it
bool isOwn(VarDecl const *variable) { return owner(variable) && variable->hasLocalStorage(); }

// Whether each step goes up. The size of a step that is not a constant has to stay the same: then a loop that ends
// cannot have one that is zero or negative.
bool goUp(std::vector<Moves::Step> const &steps, Changed const &changed, ASTContext const &ctx) {
    return !steps.empty() && std::ranges::all_of(steps, [&](Moves::Step const &step) {
        if (!step.size)
            return true;
        Expr const *size = step.size->IgnoreParenImpCasts();
        if (auto const value = constantValue(size, ctx))
            return *value > 0;
        bool const isNumber = size->isTypeDependent() || size->getType()->isIntegerType();
        return isNumber && (isSelection(size) || subjectOf(size, {"size", "ssize", "length"})) &&
               !changed.contains(size, false);
    });
}

bool contains(Stmt const *s, Stmt const *part) {
    return s &&
           (s == part || std::ranges::any_of(s->children(), [&](Stmt const *child) { return contains(child, part); }));
}

bool isOne(Moves::Step const &step, ASTContext const &ctx) {
    return !step.size || constantValue(step.size->IgnoreParenImpCasts(), ctx) == 1;
}

// Where the counter can be when the loop starts, or nothing if that is not known. It can have counted up before. `all`:
// what the whole function does with it.
std::optional<std::vector<Expr const *>> startsOf(VarDecl const *counter, LoopParts const &loop, Moves const &all,
                                                  ASTContext const &ctx) {
    if (auto const *decls = dyn_cast_or_null<DeclStmt>(loop.init))
        if (std::ranges::contains(decls->decls(), counter))
            return initialValue(counter) ? std::optional(std::vector{initialValue(counter)}) : std::nullopt;
    if (auto const *init = dyn_cast_or_null<Expr>(loop.init)) {
        Moves moves{counter, ctx};
        moves.add(init);
        if (moves.isKnown() && moves.steps().empty() && moves.assigned().size() == 1)
            return moves.assigned();
    }
    for (auto const &step : all.steps())
        if (step.size)
            if (auto const value = constantValue(step.size->IgnoreParenImpCasts(), ctx); value && *value < 0)
                return std::nullopt;
    auto starts = all.assigned();
    if (counter->hasInit() && !isa<ParmVarDecl>(counter)) {
        auto const *init = initialValue(counter);
        if (!init)
            return std::nullopt;
        starts.push_back(init);
    }
    return starts;
}

} // namespace

// Whether `body`, which runs for every element of `container`, visibly adds elements to that.
export bool addsTo(Expr const *container, Stmt const *body, Symbols const &symbols) {
    return Changed{{body}, symbols}.grows(container);
}

// What `loop` counts up to, if every iteration brings it closer to that. A bound that grows in the loop, or that is not
// the same thing in every iteration, is not one.
export std::optional<Count> findCount(LoopParts const &loop, Symbols const &symbols, ASTContext const &ctx) {
    std::optional<Changed> changed;
    std::vector<Comparison> inCondition;
    addComparisons(loop.cond, false, inCondition);
    for (auto const &[index, comparison] : std::views::enumerate(comparisons(loop))) { // those of the condition first
        auto [op, lhs, rhs] = comparison;
        for (int side = 0; side < 2; ++side, std::swap(lhs, rhs), op = BinaryOperator::reverseComparisonOp(op)) {
            if (op != BO_LT && op != BO_LE && op != BO_NE)
                continue;
            auto const *counter = counterIn(lhs);
            if (!counter || !isOwn(counter) || mentions(rhs, counter))
                continue;
            Moves moves{counter, ctx};
            for (auto const *part : loop.repeated())
                moves.add(part);
            if (!changed)
                changed.emplace(loop.repeated(), symbols);
            if (!moves.isKnown() || !moves.assigned().empty() || !goUp(moves.steps(), *changed, ctx) ||
                !Progress{moves.steps()}.isMade(loop) || changed->moves(rhs))
                continue;
            // Another name for the counter, a pointer to it or a lambda that changes it can be made before the loop.
            FunctionDecl const *def = nullptr;
            if (!owner(counter)->hasBody(def))
                continue;
            Moves all{counter, ctx};
            all.add(def->getBody());
            if (!all.isKnown())
                continue;
            // it has to hit the bound exactly
            if (op == BO_NE && (moves.steps().size() != 1 || !isOne(moves.steps().front(), ctx)))
                continue;
            bool const isKeptWithin =
                std::cmp_less(index, inCondition.size()) &&
                std::ranges::all_of(moves.steps(), [&](Moves::Step const &step) {
                    return contains(loop.inc, step.where) || (contains(loop.cond, step.where) && isOne(step, ctx));
                });
            QualType const type = counter->getType().getNonReferenceType();
            // an iterator can only get to another one of the same container
            if (auto const *container = type->isIntegerType() ? nullptr : iteratedContainer(rhs)) {
                bool const isKept = variableOf(rhs->IgnoreImplicit()) != nullptr; // from before the loop
                if (changed->grows(container) ||
                    (isKept && !losesEnd(container) && MayGrow{container, symbols}.in(loop.repeated())))
                    continue;
                return Count{.counter = counter, .bound = rhs, .container = container};
            }
            if (type->isPointerType()) {
                if (rhs->isValueDependent() ||
                    !rhs->isNullPointerConstant(const_cast<ASTContext &>(ctx), Expr::NPC_ValueDependentIsNotNull)) {
                    auto const starts = startsOf(counter, loop, all, ctx);
                    return Count{.counter = counter,
                                 .bound = rhs,
                                 .firstPlace = starts && starts->size() == 1 ? starts->front() : nullptr,
                                 .isKeptWithin = isKeptWithin};
                }
                continue;
            }
            if (!type->isDependentType() && !type->isIntegerType())
                continue;
            auto starts = startsOf(counter, loop, all, ctx);
            if (!starts)
                continue;
            auto const bound = constantValue(rhs, ctx);
            if (bound || (!rhs->isValueDependent() && rhs->getIntegerConstantExpr(ctx))) {
                bool const isBeyond =
                    bound && op == BO_NE && std::ranges::any_of(*starts, [&](Expr const *start) {
                        return constantValue(start, ctx).value_or(1) > *bound; // what is not known is not zero or below
                    });
                if (!bound || isBeyond || (op == BO_NE && starts->empty() && *bound < 1))
                    continue;
            }
            return Count{.counter = counter, .bound = rhs, .starts = *std::move(starts), .isKeptWithin = isKeptWithin};
        }
    }
    return std::nullopt;
}

// What is known about the values of a variable in the body of a loop.
export struct Course {
    bool isOnce = false;              // whether every iteration has another one
    Expr const *most = nullptr;       // what it is at most, or one more; null if that is not known
    std::vector<Expr const *> from{}; // what it is at least, as in Count::starts
    bool isLeastKnown = false;        // whether `from` says that
};

// The course of `counter`, which `loop` declares. `count`: what the loop counts up to, if that is known.
export Course courseOf(VarDecl const *counter, LoopParts const &loop, std::optional<Count> const &count,
                       ASTContext const &ctx) {
    FunctionDecl const *def = nullptr;
    if (counter->getType()->isReferenceType() || !isOwn(counter) || !owner(counter)->hasBody(def))
        return {};
    if (count && count->counter == counter)
        return {.isOnce = true,
                .most = count->isKeptWithin ? count->bound : nullptr,
                .from = count->starts,
                .isLeastKnown = true};
    for (auto const direction : {Direction::up, Direction::down}) {
        Moves moves{counter, ctx, direction};
        for (auto const *part : loop.repeated())
            moves.add(part);
        Moves all{counter, ctx, direction}; // see findCount
        all.add(def->getBody());
        // without a bound, a step of an unknown size can be zero
        bool const isOneWay = !moves.steps().empty() && std::ranges::all_of(moves.steps(), [&](auto const &step) {
            return !step.size || constantValue(step.size->IgnoreParenImpCasts(), ctx).value_or(0) > 0;
        });
        if (isOneWay && moves.isKnown() && moves.assigned().empty() && all.isKnown() &&
            Progress{moves.steps()}.isMade(loop))
            return {.isOnce = true, .most = direction == Direction::down ? initialValue(counter) : nullptr};
    }
    return {};
}

} // namespace csa
