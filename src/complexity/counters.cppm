// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Whether a loop counts up to something. What a variable is compared with says how often a loop runs only if every
// iteration moves that variable towards it, from a start that is not beyond it. Nothing is assumed about other loops.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"

#include <algorithm>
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
    bool isProven = true;                  // whether nothing else changes the counter; if not, there is no size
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

// Every way in which a statement uses a variable: how it counts up, what else is assigned to it, and whether that is
// all that happens to it.
class Moves {
  public:
    struct Step {
        Stmt const *where;
        Expr const *size; // or null for one
    };

    Moves(VarDecl const *variable, ASTContext const &ctx, int depth = 0)
        : variable_(variable), ctx_(ctx), depth_(depth) {}

    void add(Stmt const *s) {
        s = withoutWrappers(s);
        if (!s || isa<UnaryExprOrTypeTraitExpr, CXXNoexceptExpr>(s)) // not evaluated
            return;
        if (auto const *ref = dyn_cast<DeclRefExpr>(s)) {
            if (ref->getDecl() == variable_)
                addUse(ref);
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
                    use_ = Use::changed;
            for (auto const *init : lambda->capture_inits())
                add(init);
            // when it is called is not known
            auto const changes = steps_.size() + assigned_.size();
            add(lambda->getBody());
            if (steps_.size() + assigned_.size() != changes)
                use_ = Use::changed;
        } else {
            for (auto const *child : s->children())
                add(child);
        }
        parents_.pop_back();
    }

    // whether nothing else happens to the variable, as far as that can be seen in a template
    bool isKnown() const { return use_ != Use::changed; }
    // whether nothing else can happen to it at all
    bool isProven() const { return use_ == Use::read; }
    std::vector<Step> const &steps() const { return steps_; }
    std::vector<Expr const *> const &assigned() const { return assigned_; }

  private:
    VarDecl const *variable_;
    ASTContext const &ctx_;
    int depth_; // of the functions that it is passed to
    std::vector<Stmt const *> parents_;
    // What is done with the variable. `unclear`: something that depends on template parameters may change it.
    enum class Use { read, unclear, changed };
    Use use_ = Use::read;
    std::vector<Step> steps_;
    std::vector<Expr const *> assigned_;

    // `++i`, `i += 2`, `i = i + 2` and `i = n`
    bool addChange(Expr const *e, Operation const &op) {
        if (isIncrement(op)) {
            steps_.push_back({e, nullptr});
        } else if (op.kind == OO_PlusEqual) {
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
        addUse(e);
        return true;
    }

    // `2` in `i + 2` and `2 + i`
    Expr const *addedTo(Expr const *e) const {
        auto const *sum = dyn_cast<BinaryOperator>(e->IgnoreParenImpCasts());
        if (!sum || sum->getOpcode() != BO_Add)
            return nullptr;
        if (variableOf(sum->getLHS()->IgnoreParenImpCasts()) == variable_)
            return sum->getRHS();
        return variableOf(sum->getRHS()->IgnoreParenImpCasts()) == variable_ ? sum->getLHS() : nullptr;
    }

    // Nothing is looked up anymore once the variable is changed: that can follow many calls.
    void addUse(Expr const *e) {
        if (use_ != Use::changed)
            use_ = std::max(use_, useOf(e));
    }

    // Whether what is around `e`, which refers to the variable, only reads it. What is not recognized may change it.
    Use useOf(Expr const *e) const {
        Use other = Use::changed; // what it is if it is not proven to be read
        for (std::size_t i = parents_.size();; --i) {
            if (e->getType().isConstQualified() || i == 0)
                return Use::read;
            if (!e->isGLValue()) {
                if (!canBeVariable(e))
                    return Use::read;
                other = Use::unclear;
            }
            Stmt const *parent = parents_[i - 1];
            if (auto const *decls = dyn_cast<DeclStmt>(parent)) // a reference to it, or a template
                return std::ranges::fold_left(decls->decls(), Use::read, [&](Use use, Decl const *decl) {
                    auto const *variable = dyn_cast<ValueDecl>(decl);
                    if (!variable || isNumber(variable->getType()) ||
                        ctx_.hasSameUnqualifiedType(variable->getType(), e->getType()))
                        return use;
                    return std::max(use, variable->getType()->isReferenceType() ? other : Use::unclear);
                });
            auto const *outer = dyn_cast<Expr>(parent);
            if (!outer || isa<LambdaExpr>(outer)) // capturing it is not a use of it
                return Use::read;
            if (auto const *cast = dyn_cast<ImplicitCastExpr>(outer); cast && cast->getCastKind() == CK_LValueToRValue)
                return Use::read;
            if (outer->isInstantiationDependent()) {
                if (!isa<UnaryOperator>(outer) || cast<UnaryOperator>(outer)->getOpcode() != UO_AddrOf)
                    other = Use::unclear;
                if (auto const isOnlyRead = isReadByDependent(outer, e, i - 1))
                    return *isOnlyRead ? Use::read : other;
            }
            if (auto const *comma = dyn_cast<BinaryOperator>(outer)) {
                if (comma->getOpcode() != BO_Comma)
                    return other;
                if (withoutWrappers(comma->getLHS()) == withoutWrappers(e))
                    return Use::read;
            } else if (auto const *call = dyn_cast<CallExpr>(outer)) {
                if (movedFrom(call))
                    return e->getType()->isArithmeticType() ? Use::read : other;
                return std::min(useBy(call, e), other);
            } else if (!isa<ConditionalOperator, ImplicitCastExpr>(outer)) {
                return other;
            }
            e = outer;
        }
    }

    // Whether `e` can be the variable itself, although Clang says that it is a value because its type is not known yet:
    // `(t, i)`, `(b ? i : t)` and `(i += t)`
    static bool canBeVariable(Expr const *e) {
        return e->isTypeDependent() && isa<ConditionalOperator, BinaryOperator>(e);
    }

    Use useBy(CallExpr const *call, Expr const *e) const {
        auto when = [](bool isRead) { return isRead ? Use::read : Use::changed; };
        auto const *op = dyn_cast<CXXOperatorCallExpr>(call);
        if (op && withoutWrappers(op->getArg(0)) == e)
            return when(llvm::is_contained({OO_Star, OO_Arrow, OO_Subscript, OO_Plus, OO_Minus}, op->getOperator()));
        auto const *callee = call->getDirectCallee();
        if (!callee)
            return Use::changed;
        // the arguments of these are only copied into something new
        if (callee->isInStdNamespace() && callee->getIdentifier() &&
            llvm::is_contained({"emplace", "emplace_back", "emplace_front", "try_emplace", "make_pair", "make_tuple",
                                "make_unique", "make_shared"},
                               callee->getName()))
            return when(e->getType()->isArithmeticType());
        if (call->isInstantiationDependent()) // the arguments of an operator are converted already
            return when(!op && isReadByAll({callee}, call->arguments(), e));
        FunctionDecl const *def = nullptr;
        if (depth_ > 4 || !callee->hasBody(def))
            return Use::changed;
        // the object of `f(i)` is an argument, but not a parameter
        unsigned const first = op && isa<CXXMethodDecl>(callee) && !cast<CXXMethodDecl>(callee)->isStatic() ? 1 : 0;
        for (unsigned i = first; i < call->getNumArgs(); ++i) {
            if (withoutWrappers(call->getArg(i)) != e)
                continue;
            if (i - first >= def->getNumParams())
                return Use::changed;
            Moves inside{def->getParamDecl(i - first), ctx_, depth_ + 1};
            inside.add(def->getBody());
            return inside.steps().empty() && inside.assigned().empty() ? inside.use_ : Use::changed;
        }
        return Use::changed;
    }

    // Whether something of this type is a value of its own, and not another name for what it is made from. A template
    // parameter is taken for a type of values, but `typename X::type` can be anything. So is a known class, although it
    // can refer to the variable, as `std::reference_wrapper` does.
    static bool isValue(QualType type) {
        return !type->isReferenceType() && (!type->isDependentType() || type->isPointerType() ||
                                            type->getAs<TemplateTypeParmType>() || recordOf(type));
    }

    // Whether `function` gets a value or a reference to const for the parameter `index`. A `T &&` cannot refer to a
    // variable, unless the function is a template itself: then `T` can be a reference.
    static bool isOnlyGivenValue(FunctionDecl const *function, std::size_t index) {
        if (index >= function->getNumParams())
            return false;
        QualType const type = function->getParamDecl(index)->getType();
        if (!type->isReferenceType())
            return isValue(type);
        return type->getPointeeType().isConstQualified() ||
               (type->isRValueReferenceType() && isValue(type->getPointeeType()) &&
                !function->getDescribedFunctionTemplate());
    }

    // The same as useOf for `outer`, which depends on template parameters, or nothing if that has no other meaning
    // than elsewhere. `parent`: which of the parents `outer` is. These are known to read the counter:
    // - an operator that does so for numbers. That an operator of a template parameter can do anything else is said for
    //   all of the function;
    // - a conversion to a value that is not of a class;
    // - a call, if all functions that it can mean get a value or a reference to const. If none is known, the result
    //   says that the call is not. What that does with the counter is a part of it;
    // - what the function ends with.
    std::optional<bool> isReadByDependent(Expr const *outer, Expr const *e, std::size_t parent) const {
        if (isa<RecoveryExpr>(outer)) // code with errors, which is shown as well
            return true;
        auto const op = operation(outer);
        if (op && op->kind == OO_Amp && !op->rhs) // a pointer to it, also in a `return`
            return false;
        if (isInReturn(parent) || isa<ArraySubscriptExpr>(outer)) // there is no iteration after a `return`
            return true;
        if (op && op->kind != OO_Comma)
            return (isReadByOperator(*op, e) || isShift(*op, parent)) &&
                   isReadByOverloads(dyn_cast<CXXOperatorCallExpr>(outer), e);
        if (auto const *call = dyn_cast<CallExpr>(outer); call && !call->getDirectCallee())
            return isReadByUnresolved(call, e);
        if (isa<MemberExpr, CXXDependentScopeMemberExpr, UnresolvedMemberExpr>(outer))
            return isReadByMember(outer, parent);
        // `T{i, y}`, `T x(i, y)` and `T x{i, y}` have a list of values in between
        Stmt const *made = isa<ParenListExpr, InitListExpr>(outer) && parent > 0 ? parents_[parent - 1] : outer;
        if (auto const *cast = dyn_cast<ExplicitCastExpr>(made))
            return isNumber(cast->getTypeAsWritten());
        if (auto const *value = dyn_cast<CXXUnresolvedConstructExpr>(made))
            return isNumber(value->getTypeAsWritten());
        if (auto const *decls = dyn_cast<DeclStmt>(made))
            return std::ranges::all_of(decls->decls(), [](Decl const *decl) {
                auto const *variable = dyn_cast<VarDecl>(decl);
                return !variable || isNumber(variable->getType());
            });
        return std::nullopt;
    }

    // Whether this is a type of values, and not a class, which can keep a reference to what it is made from. `auto` is
    // the type of the counter itself, but `decltype(auto)` can be a reference to it.
    static bool isNumber(QualType type) {
        if (auto const *placeholder = dyn_cast<AutoType>(type.getTypePtr());
            placeholder && placeholder->getDeducedType().isNull())
            return !placeholder->isDecltypeAuto();
        return isValue(type) && !isa<DeducedTemplateSpecializationType>(type.getTypePtr()) &&
               (type->isPointerType() || !recordOf(type));
    }

    // the same for a call of which it is not known yet which function it calls
    bool isReadByUnresolved(CallExpr const *call, Expr const *e) const {
        Expr const *callee = call->getCallee()->IgnoreParenImpCasts();
        auto isGivenReference = [](auto const *known) { // `f<int &>(i)`: then no parameter is known to be a value
            return known && std::ranges::any_of(known->template_arguments(), [](TemplateArgumentLoc const &argument) {
                       return argument.getArgument().getKind() == TemplateArgument::Type &&
                              !isValue(argument.getArgument().getAsType());
                   });
        };
        // The result only says that the call is not known if the function is a template. It does not for a generic
        // lambda in another function, or in an instance.
        auto const named = namedBy(callee);
        return (!named.empty() || variable_->getDeclContext()->isDependentContext()) &&
               !isGivenReference(dyn_cast<OverloadExpr>(callee)) &&
               !isGivenReference(dyn_cast<CXXDependentScopeMemberExpr>(callee)) &&
               isReadByAll(named, call->arguments(), e);
    }

    // Whether the function that the counter is in ends with what the parent `i` is a part of: there are only
    // expressions up to the `return`, and no exception can be caught before the end.
    bool isInReturn(std::size_t i) const {
        while (i > 0 && isa<Expr>(parents_[i - 1]))
            --i;
        return i > 0 && isa<ReturnStmt>(parents_[i - 1]) &&
               std::ranges::none_of(parents_, llvm::IsaPred<CXXTryStmt, LambdaExpr>);
    }

    // Whether an operator only reads the operand `e`, if it does what it does for numbers and iterators. `in >> i`
    // changes it if `in` is a stream.
    static bool isReadByOperator(Operation const &op, Expr const *e) {
        if (withoutWrappers(op.lhs) != e)
            return op.kind != OO_GreaterGreater;
        return llvm::is_contained({OO_Star,         OO_Arrow,      OO_Subscript,     OO_Plus,      OO_Minus,
                                   OO_Slash,        OO_Percent,    OO_Amp,           OO_Pipe,      OO_Caret,
                                   OO_Tilde,        OO_Exclaim,    OO_Less,          OO_Greater,   OO_LessEqual,
                                   OO_GreaterEqual, OO_EqualEqual, OO_ExclaimEqual,  OO_Spaceship, OO_AmpAmp,
                                   OO_PipePipe,     OO_LessLess,   OO_GreaterGreater},
                                  op.kind);
    }

    // Whether `op`, which is the parent `i`, is a `>>` that shifts a number: something is calculated with the result,
    // as in
    // `(bits >> i) & 1`. That is not possible with a stream.
    bool isShift(Operation const &op, std::size_t i) const {
        while (i > 0 && isa<ParenExpr>(parents_[i - 1]))
            --i;
        auto const around = i > 0 ? operation(parents_[i - 1]) : std::nullopt;
        return op.kind == OO_GreaterGreater && around && around->rhs &&
               llvm::is_contained({OO_Amp, OO_Pipe, OO_Caret, OO_Plus, OO_Minus, OO_Star, OO_Slash, OO_Percent},
                                  around->kind);
    }

    // The same for the overloads of it that are visible, if any. It can also be the built-in one. Those of the standard
    // library do what isReadByOperator says.
    static bool isReadByOverloads(CXXOperatorCallExpr const *op, Expr const *e) {
        Named overloads = op ? namedBy(op->getCallee()) : Named{};
        std::erase_if(overloads, [](auto const *decl) { return decl->getUnderlyingDecl()->isInStdNamespace(); });
        return overloads.empty() || isReadByAll(overloads, op->arguments(), e, false);
    }

    // Whether selecting `member` from the counter leaves that alone: with `->`, which only reads an iterator, or as a
    // call of a function that is const.
    bool isReadByMember(Expr const *member, std::size_t parent) const {
        auto isArrow = [](auto const *selected) { return selected && selected->isArrow(); };
        auto const *known = dyn_cast<MemberExpr>(member);
        if (isArrow(known) || isArrow(dyn_cast<CXXDependentScopeMemberExpr>(member)) ||
            isArrow(dyn_cast<UnresolvedMemberExpr>(member)))
            return true;
        auto const *call = parent > 0 ? dyn_cast<CallExpr>(parents_[parent - 1]) : nullptr;
        return call && withoutWrappers(call->getCallee()) == member &&
               std::ranges::all_of(known ? Named{known->getMemberDecl()} : namedBy(member), [](auto const *decl) {
                   auto const *method = dyn_cast_or_null<CXXMethodDecl>(decl->getUnderlyingDecl()->getAsFunction());
                   return method && (method->isStatic() || method->isConst());
               });
    }

    using Named = std::vector<NamedDecl const *>;

    // What a callee that depends on template parameters can stand for, as far as that is known; nothing if it is not. A
    // call with a qualifier is only given a cost if it cannot change what it is given, and is unknown otherwise.
    static Named namedBy(Expr const *callee) {
        callee = callee->IgnoreParenImpCasts();
        if (auto const *overloads = dyn_cast<OverloadExpr>(callee))
            return {overloads->decls_begin(), overloads->decls_end()};
        auto const *member = dyn_cast<CXXDependentScopeMemberExpr>(callee);
        auto const *record = member && !member->getQualifier() ? recordOf(member->getBaseType()) : nullptr;
        if (!record || !record->hasDefinition())
            return {};
        QualType const object = member->isArrow() ? member->getBaseType()->getPointeeType() : member->getBaseType();
        auto const *special = object.isNull() ? nullptr : object->getAs<TemplateSpecializationType>();
        if (special && std::ranges::any_of(special->template_arguments(), [](TemplateArgument const &argument) {
                return argument.getKind() == TemplateArgument::Type && argument.getAsType()->isReferenceType();
            }))
            return {record}; // `Box<int &>`: then no parameter is known to be a value
        // Another class for some template arguments can have any function of that name. The standard library has them,
        // but they take the same.
        if (auto const *pattern = record->getDescribedClassTemplate(); pattern && !record->isInStdNamespace()) {
            llvm::SmallVector<ClassTemplatePartialSpecializationDecl *> partial;
            pattern->getPartialSpecializations(partial);
            if (!partial.empty() || std::ranges::any_of(pattern->specializations(), [](auto const *instance) {
                    return instance->isExplicitSpecialization();
                }))
                return {record};
        }
        return std::ranges::to<Named>(record->lookup(member->getMember()));
    }

    // Whether each function in `named` that accepts this number of arguments only gets the value of `e`, which is one
    // of them. Also if nothing is named: then the call is unknown. `isOneCalled`: whether it has to be one of these.
    static bool isReadByAll(Named const &named, auto const &arguments, Expr const *e, bool isOneCalled = true) {
        std::vector<Expr const *> const args(arguments.begin(), arguments.end());
        auto const index = std::ranges::find(args, static_cast<Stmt const *>(e), withoutWrappers) - args.begin();
        bool isFound = named.empty() || !isOneCalled;
        for (auto const *decl : named) {
            auto const *fd = decl->getUnderlyingDecl()->getAsFunction();
            if (!fd || fd->hasCXXExplicitFunctionObjectParameter() ||
                std::ranges::any_of(args, llvm::IsaPred<PackExpansionExpr>))
                return false;
            bool const isAnyNumber =
                fd->isVariadic() || std::ranges::any_of(fd->parameters(), [](auto const *parameter) {
                    return parameter->isParameterPack();
                });
            if (args.size() < fd->getMinRequiredArguments() || (args.size() > fd->getNumParams() && !isAnyNumber))
                continue;
            if (!isOnlyGivenValue(fd, static_cast<std::size_t>(index)))
                return false;
            isFound = true;
        }
        return isFound;
    }
};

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
        if (auto const *ref = dyn_cast<DeclRefExpr>(e); ref && declared_.contains(ref->getDecl()))
            return true;
        if (isa<DeclRefExpr, MemberExpr, CXXDependentScopeMemberExpr, ArraySubscriptExpr, CXXOperatorCallExpr>(e) ||
            (isa<UnaryOperator>(e) && cast<UnaryOperator>(e)->getOpcode() == UO_Deref)) {
            std::string const text = symbols_.print(e);
            if (changed_.contains(text) || (!orLess && decreased_.contains(text)))
                return true;
        }
        return std::ranges::any_of(e->children(), [&](Stmt const *child) { return contains(child, orLess); });
    }

    // Whether elements are added to `container`, or something is assigned to it. Which one it is was decided before the
    // loop: `i` may change in a loop over `rows[i]`.
    bool grows(Expr const *container) const {
        std::string const name = symbols_.print(container->IgnoreParenImpCasts());
        return changed_.contains(name);
    }

  private:
    Symbols const &symbols_;
    std::set<ValueDecl const *> declared_;
    std::set<std::string> changed_;
    std::set<std::string> decreased_;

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
        } else if (auto const *call = dyn_cast<CXXMemberCallExpr>(s)) {
            auto const *method = call->getMethodDecl();
            if (method && method->getIdentifier() &&
                llvm::is_contained({"push_back", "push_front", "push", "emplace_back", "emplace_front", "emplace",
                                    "try_emplace", "insert", "insert_or_assign", "append", "assign", "resize"},
                                   method->getName()))
                changed_.insert(symbols_.print(call->getImplicitObjectArgument()->IgnoreParenImpCasts()));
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
            auto const *member = dyn_cast<MemberExpr>(e);
            e = member ? member->getBase()->IgnoreParenImpCasts() : nullptr;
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

    static bool onlyReads(FunctionDecl const *fd) {
        auto const *method = dyn_cast_or_null<CXXMethodDecl>(fd);
        if (method && (method->isConst() || method->isStatic()))
            return true;
        return fd && (method ? method->getParent()->isInStdNamespace() : fd->isInStdNamespace()) &&
               fd->getIdentifier() &&
               llvm::is_contained({"begin", "end", "rbegin", "rend", "front", "back", "find", "lower_bound",
                                   "upper_bound", "equal_range", "at", "erase", "pop_front", "pop_back", "clear"},
                                  fd->getName());
    }

    bool in(Stmt const *s) const {
        if (!s)
            return false;
        if (auto const *cast = dyn_cast<ImplicitCastExpr>(s)) { // read, or passed as a constant
            QualType const type = cast->getType();
            bool const isRead = cast->getCastKind() == CK_LValueToRValue || type.isConstQualified() ||
                                (type->isPointerType() && type->getPointeeType().isConstQualified());
            if (isRead && isPart(cast->getSubExpr()))
                return false;
        } else if (auto const *member = dyn_cast<MemberExpr>(s);
                   member && !isa<CXXMethodDecl>(member->getMemberDecl())) {
            if (!isPart(member) && isPart(member->getBase())) // another part of the same object
                return false;
        } else if (auto const *call = dyn_cast<CallExpr>(s); call && onlyReads(call->getDirectCallee())) {
            auto const *method = dyn_cast<CXXMemberCallExpr>(call);
            auto const *object = method ? method->getImplicitObjectArgument() : nullptr;
            if (object && !isPart(object) && in(object))
                return true;
            return std::ranges::any_of(call->arguments(),
                                       [&](Expr const *argument) { return !isPart(argument) && in(argument); });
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

bool isOne(Moves::Step const &step, ASTContext const &ctx) {
    return !step.size || constantValue(step.size->IgnoreParenImpCasts(), ctx) == 1;
}

// The number that a counter gets from `e`: `x` for `{x}` if that has no type of its own, as in a template. Null if it
// is not known to be one number, so that it does not count as zero. `{}` is zero, and stays as it is. So does a list
// that has a type: it shows in the result that there is a start, whatever is in it.
Expr const *startValue(Expr const *e) {
    while (auto const *list = dyn_cast<InitListExpr>(e->IgnoreParenImpCasts())) {
        if (list->getNumInits() == 0 || !list->getType()->isVoidType())
            return list;
        if (list->getNumInits() != 1 || isa<PackExpansionExpr>(list->getInit(0)))
            return nullptr;
        e = list->getInit(0);
    }
    QualType const type = e->IgnoreParenImpCasts()->getType();
    return type->isDependentType() || type->isArithmeticType() || type->isEnumeralType() ? e : nullptr;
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

namespace {

// What `loop` counts up to, if every iteration brings it closer to that. A bound that grows in the loop, or that is not
// the same thing in every iteration, is not one. This does not need a proof that the counter is only read, see
// findCount.
std::optional<Count> chooseCount(LoopParts const &loop, Symbols const &symbols, ASTContext const &ctx) {
    std::optional<Changed> changed;
    for (auto [op, lhs, rhs] : comparisons(loop)) {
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
                !Progress{moves.steps()}.isMade(loop) || changed->contains(rhs, true))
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
                    !rhs->isNullPointerConstant(const_cast<ASTContext &>(ctx), Expr::NPC_ValueDependentIsNotNull))
                    return Count{.counter = counter, .bound = rhs};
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
            // a step can come before the first comparison
            if (bound && op == BO_NE && std::ranges::any_of(*starts, [&](Expr const *start) {
                    Expr const *value = startValue(start);
                    return value && constantValue(value, ctx).value_or(0) >= *bound;
                }))
                return std::nullopt;
            return Count{.counter = counter, .bound = rhs, .starts = *std::move(starts)};
        }
    }
    return std::nullopt;
}

} // namespace

// The same, or without a size if it is not proven that this is right: if something may change the counter in a
// template, or if it is not known where the counter starts. Another counter does not take its place then: a function
// that is called can make the bound of that other one larger.
export std::optional<Count> findCount(LoopParts const &loop, Symbols const &symbols, ASTContext const &ctx) {
    auto count = chooseCount(loop, symbols, ctx);
    if (!count)
        return std::nullopt;
    Moves all{count->counter, ctx};
    all.add(owner(count->counter)->getBody());
    count->isProven = all.isProven();
    std::ranges::transform(count->starts, count->starts.begin(), startValue);
    return std::ranges::contains(count->starts, nullptr) ? std::nullopt : count;
}

} // namespace csa
