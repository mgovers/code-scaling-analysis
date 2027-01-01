// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Whether a size that depends on a variable can still be taken for what it was at the start of the function. That is
// only so if every use of the variable is one that is known to leave the size alone: anything that is not recognized
// here counts as a change. This does not look at the order of the statements, nor at other names for the same object.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/OperationKinds.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"
#include "clang/AST/Type.h"
#include "clang/Basic/CharInfo.h"
#include "clang/Basic/SourceLocation.h"
#include "clang/Basic/TokenKinds.h"
#include "clang/Lex/Lexer.h"
#include "llvm/ADT/STLFunctionalExtras.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

export module csa.changes;

import csa.polynomial;
import csa.symbols;

using namespace clang;

namespace csa {

// whether an object of this type has a size of its own; a reference is another name for something that has
export bool isContainer(QualType type) {
    auto const *record = type->getAsCXXRecordDecl();
    if (auto const *special = type->getAs<TemplateSpecializationType>(); special && !record) // `Matrix<T>`
        if (auto const *made = dyn_cast_or_null<ClassTemplateDecl>(special->getTemplateName().getAsTemplateDecl()))
            record = made->getTemplatedDecl();
    if (!record || !record->hasDefinition())
        return false;
    DeclarationName const begin = &record->getASTContext().Idents.get("begin");
    auto hasBegin = [&](CXXRecordDecl const *r) { return !r->lookup(begin).empty(); };
    return hasBegin(record) || !record->forallBases([&](CXXRecordDecl const *base) { return !hasBegin(base); });
}

// `x` in `std::move(x)`, `std::forward<T>(x)` and `std::as_const(x)`, which are `x` itself, or null
export Expr const *movedFrom(Expr const *e) {
    auto const *call = dyn_cast<CallExpr>(e);
    auto const *callee = call ? call->getDirectCallee() : nullptr;
    if (!callee || call->getNumArgs() != 1 || !callee->isInStdNamespace() || !callee->getIdentifier())
        return nullptr;
    StringRef const name = callee->getName();
    return name == "move" || name == "forward" || name == "as_const" ? call->getArg(0) : nullptr;
}

// `x` if `return x;` is all that `callee` does, and nothing else can be called instead
export Expr const *returned(FunctionDecl const *callee) {
    auto const *method = dyn_cast<CXXMethodDecl>(callee);
    FunctionDecl const *def = nullptr;
    if ((method && method->isVirtual()) || callee->isWeak() || !callee->hasBody(def) || def->isDependentContext())
        return nullptr;
    auto const *body = dyn_cast<CompoundStmt>(def->getBody());
    auto const *only = body && body->size() == 1 ? dyn_cast<ReturnStmt>(body->body_front()) : nullptr;
    return only ? only->getRetValue() : nullptr;
}

// The member that a range of this class goes through, if it does nothing else: its `begin()` and `end()` return those
// of a member that is a container of the standard library.
export FieldDecl const *walkedMember(CXXRecordDecl const *record) {
    if (!record || !record->hasDefinition() || record->isDependentContext())
        return nullptr;
    FieldDecl const *result = nullptr;
    for (char const *name : {"begin", "end"}) {
        auto const methods = record->lookup(&record->getASTContext().Idents.get(name));
        for (auto const *decl : methods) {
            auto const *method = dyn_cast<CXXMethodDecl>(decl);
            auto const *value = method ? returned(method) : nullptr;
            auto const *call = value ? dyn_cast<CXXMemberCallExpr>(value->IgnoreImplicit()) : nullptr;
            auto const *member =
                call ? dyn_cast<MemberExpr>(call->getImplicitObjectArgument()->IgnoreParenImpCasts()) : nullptr;
            auto const *field = member && isa<CXXThisExpr>(member->getBase()->IgnoreParenImpCasts())
                                    ? dyn_cast<FieldDecl>(member->getMemberDecl())
                                    : nullptr;
            if (!field || !call->getMethodDecl()->getParent()->isInStdNamespace() ||
                call->getMethodDecl()->getDeclName() != method->getDeclName() || (result && field != result))
                return nullptr;
            result = field;
        }
        if (methods.empty())
            return nullptr;
    }
    return result;
}

// Where a number, or a container with a size, is stored: from a variable, or the current object if that is null,
// through members, elements ("[]", whichever one it is) and pointers ("*").
export struct Place {
    ValueDecl const *variable = nullptr;
    std::vector<std::string> steps = {};
    bool isContainer = false; // what matters is how many elements it has, and not what they are
    bool isCursor = false;    // the variable is a pointer or iterator that goes along the elements
    bool isElement = false;   // the variable is an element that a loop names

    auto operator<=>(Place const &) const = default;
};

namespace {

bool isOneOf(NamedDecl const *decl, std::initializer_list<std::string_view> names) {
    return decl->getIdentifier() && std::ranges::contains(names, std::string_view{decl->getName()});
}

} // namespace

// whether `record`, a class of the standard library, is one that keeps its elements in itself
export bool ownsElements(CXXRecordDecl const *record) {
    return isOneOf(record, {"vector", "array", "deque", "list", "forward_list", "basic_string", "map", "multimap",
                            "set", "multiset", "unordered_map", "unordered_multimap", "unordered_set",
                            "unordered_multiset", "pair", "optional"});
}

// whether `isElement` holds for all types that `container` is made with, except for what has no state
export bool areElements(ClassTemplateSpecializationDecl const *container,
                        llvm::function_ref<bool(QualType)> isElement) {
    return std::ranges::all_of(container->getTemplateArgs().asArray(), [&](TemplateArgument const &argument) {
        if (argument.getKind() != TemplateArgument::Type)
            return true;
        auto const *policy = argument.getAsType()->getAsCXXRecordDecl();
        return (policy && policy->isInStdNamespace() &&
                isOneOf(policy, {"allocator", "less", "greater", "hash", "equal_to", "char_traits"})) ||
               isElement(argument.getAsType());
    });
}

// Whether nothing can be written through a constant of this type: it has no pointers or references to something that is
// not constant, and nothing mutable.
bool isConstantAllTheWay(QualType type, int depth = 0) {
    type = type.getCanonicalType();
    if (type->isDependentType() || depth > 8)
        return false;
    if (type->isPointerType() || type->isReferenceType()) {
        QualType const pointee = type->getPointeeType();
        return pointee->isFunctionType() || (pointee.isConstQualified() && isConstantAllTheWay(pointee, depth + 1));
    }
    if (auto const *array = type->getAsArrayTypeUnsafe())
        return isConstantAllTheWay(array->getElementType(), depth + 1);
    auto const *record = type->getAsCXXRecordDecl();
    if (!record)
        return type->isArithmeticType() || type->isEnumeralType();
    if (!record->hasDefinition())
        return false;
    if (record->isInStdNamespace()) {
        auto const *container = dyn_cast<ClassTemplateSpecializationDecl>(record);
        if (container && isOneOf(container, {"span", "shared_ptr", "unique_ptr"})) { // like a pointer
            QualType const pointee = container->getTemplateArgs().get(0).getAsType();
            return pointee.isConstQualified() && isConstantAllTheWay(pointee, depth + 1);
        }
        return container && (isOneOf(container, {"basic_string_view"}) || ownsElements(container)) &&
               areElements(container, [&](QualType element) { return isConstantAllTheWay(element, depth + 1); });
    }
    return std::ranges::all_of(record->bases(),
                               [&](auto const &base) { return isConstantAllTheWay(base.getType(), depth + 1); }) &&
           std::ranges::all_of(record->fields(), [&](FieldDecl const *field) {
               return !field->isMutable() && isConstantAllTheWay(field->getType(), depth + 1);
           });
}

namespace {

// The types of which `s` casts a `const` away, as in `const_cast<int &>(r)`: a constant of such a type may be written.
void findCastAway(Stmt const *s, std::vector<QualType> &types) {
    if (!s)
        return;
    if (auto const *cast = dyn_cast<ExplicitCastExpr>(s)) {
        Expr const *from = cast->getSubExpr()->IgnoreParenImpCasts();
        QualType to = cast->getType();
        QualType old = from->getType();
        if (!cast->isGLValue()) {
            to = to->getPointeeType();
            old = old->isArrayType() ? old->getAsArrayTypeUnsafe()->getElementType() : old->getPointeeType();
        }
        bool const isUnknown = isa<CXXConstCastExpr>(cast) &&
                               (to.isNull() || old.isNull() || to->isDependentType() || old->isDependentType());
        if (isUnknown || (!to.isNull() && !old.isNull() && old.isConstQualified() && !to.isConstQualified()))
            types.push_back(isUnknown || old->isVoidType() ? QualType{} : old.getCanonicalType().getUnqualifiedType());
    }
    for (auto const *child : s->children())
        findCastAway(child, types);
}

// Calls `onUse` for every variable and `this` that is used in `s`, with the statements around it, until it returns
// false. Returns whether it never did.
bool forEachUse(Stmt const *s, std::vector<Stmt const *> &parents, auto const &onUse) {
    if (!s || isa<UnaryExprOrTypeTraitExpr, CXXNoexceptExpr>(s)) // not evaluated
        return true;
    if (auto const *lambda = dyn_cast<LambdaExpr>(s)) { // capturing a variable is not a use of it
        if (!forEachUse(lambda->getBody(), parents, onUse))
            return false;
        parents.push_back(s); // what the lambda does with the value of an initializer is not followed
        bool const result = std::ranges::all_of(lambda->captures(), [&](LambdaCapture const &capture) {
            auto const *init = capture.capturesVariable() ? dyn_cast<VarDecl>(capture.getCapturedVar()) : nullptr;
            return !init || !init->isInitCapture() || forEachUse(init->getInit(), parents, onUse);
        });
        parents.pop_back();
        return result;
    }
    if (isa<DeclRefExpr, CXXThisExpr>(s) && !onUse(cast<Expr>(s), parents))
        return false;
    parents.push_back(s);
    bool result = false;
    if (auto const *loop = dyn_cast<CXXForRangeStmt>(s)) // as it is written
        result = forEachUse(loop->getInit(), parents, onUse) && forEachUse(loop->getRangeInit(), parents, onUse) &&
                 forEachUse(loop->getBody(), parents, onUse);
    else
        result =
            std::ranges::all_of(s->children(), [&](Stmt const *child) { return forEachUse(child, parents, onUse); });
    parents.pop_back();
    return result;
}

// the variable that `use` is a use of, or null for `this`
ValueDecl const *usedVariable(Expr const *use) {
    auto const *ref = dyn_cast<DeclRefExpr>(use);
    return ref ? ref->getDecl() : nullptr;
}

// what is declared in `s`, and what lambdas in it have a copy of
void findDeclared(Stmt const *s, std::set<Decl const *> &declared, std::set<ValueDecl const *> &copied) {
    if (!s)
        return;
    if (auto const *decls = dyn_cast<DeclStmt>(s))
        declared.insert(decls->decl_begin(), decls->decl_end());
    if (auto const *lambda = dyn_cast<LambdaExpr>(s))
        for (auto const &capture : lambda->captures())
            if (capture.capturesVariable() && capture.getCaptureKind() == LCK_ByCopy)
                copied.insert(capture.getCapturedVar());
    for (auto const *child : s->children())
        findDeclared(child, declared, copied);
}

} // namespace

// A statement in which more than one thing is looked up, so that it is only gone through once
struct Code {
    struct Use {
        Expr const *what;
        std::vector<Stmt const *> parents;
    };
    std::map<ValueDecl const *, std::vector<Use>> uses = {};
    std::set<Decl const *> declared = {};
    std::set<ValueDecl const *> copied = {}; // by a lambda
    std::vector<QualType> castAway = {};     // see findCastAway

    explicit Code(Stmt const *s) {
        std::vector<Stmt const *> parents;
        forEachUse(s, parents, [&](Expr const *use, auto const &around) {
            uses[usedVariable(use)].emplace_back(use, around);
            return true;
        });
        findDeclared(s, declared, copied);
        findCastAway(s, castAway);
    }
};

// What the code that is analyzed does with places. It remembers what it looked up.
export class Changes {
  public:
    // Whether what is stored at `place` may differ in `body` from what it is at the start of it. `function` is the body
    // of the whole function. If the variable is a cursor, for the elements that it goes along.
    // What happens in `except`, a part of the body, does not count.
    bool mayChange(Place const &place, Stmt const *body, Stmt const *function, Stmt const *except = nullptr);

    // Whether the local iterator or pointer `variable` may get out of the container that it starts in, with what
    // `body`, that of its function, does. `leadsBack`: whether a value that is assigned to it is proven to lead there.
    bool mayLeave(VarDecl const *variable, Stmt const *body, llvm::function_ref<bool(Expr const *)> leadsBack);

    // EXPERIMENT: whether `body` may write something behind a pointer, iterator or reference, so that an element of a
    // container from outside can have another size. Lists what is safe.
    // `numbers`: whether the sizes are numbers in the elements, and not how many elements a container has.
    bool mayChangeElements(Stmt const *body, Stmt const *function, bool numbers);

    // whether `variable` is declared in `body`
    bool declares(Stmt const *body, ValueDecl const *variable) { return codeOf(body).declared.contains(variable); }

    // whether a lambda in `body` has a copy of `variable`, which it uses by the same name
    bool isCopied(Stmt const *body, ValueDecl const *variable) { return codeOf(body).copied.contains(variable); }

  private:
    std::map<Stmt const *, Code> codes_;
    std::map<std::tuple<Stmt const *, Stmt const *, Stmt const *, Place>, bool> found_;
    std::map<std::pair<Stmt const *, bool>, bool> changed_; // see mayChangeElements

    bool onlyReadsElements(Code::Use const &use, Stmt const *function, bool numbers);
    bool callsChange(Stmt const *s, bool numbers);

    Code const &codeOf(Stmt const *s) { return codes_.try_emplace(s, s).first->second; }
};

namespace {

class Uses {
  public:
    // `function` is the body of the function that the variable is used in. Without a variable, the size is a number in
    // the current object: `size_` or `limits_.low`.
    Uses(Symbol const &size, ValueDecl const *variable, Stmt const *function)
        : variable_(variable), type_(variable ? typeOf(variable) : QualType{}), function_(function) {
        std::string const text = (variable ? "" : ".") + size.name().text;
        std::string_view name = text;
        bool const isDirect = name.find_first_of("*&[(") == std::string_view::npos && !name.contains("->");
        name.remove_prefix(std::min(name.find_first_not_of("*&"), name.size()));
        std::string const spelled = variable ? variable->getNameAsString() : "";
        isVariable_ = isDirect && name == spelled;
        SizeKind const kind = size.withoutLogarithm().kind();
        if (kind == SizeKind::plain)
            subject_ = isDirect ? Subject::number : Subject::content;
        else if (type_->isRecordType() && !isIterator() &&
                 (kind != SizeKind::count || name.find_first_of("[(") != std::string_view::npos))
            subject_ = Subject::content; // the sizes of the elements of a copy
        else
            subject_ = Subject::container;
        if (name.starts_with(spelled))
            for (name.remove_prefix(spelled.size()); name.starts_with('.');) {
                name.remove_prefix(1);
                auto field = name | std::views::take_while(isAsciiIdentifier) | std::ranges::to<std::string>();
                name.remove_prefix(field.size());
                if (name.starts_with('('))
                    break; // a member function
                members_.push_back(std::move(field));
            }
    }

    // `place` must exist as long as this does. `castAway` is what findCastAway finds in the function.
    Uses(Place const &place, Stmt const *function, std::vector<QualType> const &castAway, Changes &changes)
        : variable_(place.variable), type_(variable_ ? typeOf(variable_) : QualType{}), function_(function),
          castAway_(castAway), subject_(Subject::content), isVariable_(false), place_(&place), changes_(&changes) {
        if (place.steps.empty() && variable_ && !place.isCursor && type_.getNonReferenceType()->isScalarType())
            subject_ = Subject::number; // of a pointer, only where it is matters
        std::ranges::copy(place.steps | std::views::take_while([](auto const &step) { return isMember(step); }),
                          std::back_inserter(members_));
    }

    // whether all uses of the variable in `s` leave the size alone
    bool areReads(Stmt const *s) {
        // A container is known by the same name for the caller whatever happens to it, unless it is a copy.
        if (subject_ == Subject::container && type_->isReferenceType() && !type_->getPointeeType()->isPointerType())
            return true;
        std::vector<Stmt const *> parents;
        return forEachUse(s, parents, [&](Expr const *use, auto const &around) {
            return usedVariable(use) != variable_ || isRead(use, around);
        });
    }

    // whether the use `e` of the variable, inside `parents`, leaves the size alone
    bool isRead(Expr const *e, std::vector<Stmt const *> const &parents) {
        parents_ = parents;
        auto const isAny = [&]<class T>(std::type_identity<T>) {
            return std::ranges::any_of(parents, [](Stmt const *around) { return isa<T>(around); });
        };
        if (place_ && place_->isCursor && isAny(std::type_identity<ReturnStmt>{}) &&
            !isAny(std::type_identity<LambdaExpr>{})) // EXPERIMENT: the loop is over after it
            return true;
        return isRead(e);
    }

  private:
    enum class Subject {
        number,    // the value of the variable, or of a member of it
        content,   // something else that can be found from it: behind a pointer, or an element
        container, // the number of elements of a container
    };
    ValueDecl const *variable_;
    QualType type_;
    Stmt const *function_;
    mutable std::optional<std::vector<QualType>> castAway_; // see findCastAway; null for any type
    Subject subject_;
    bool isVariable_;                      // the size is that of the variable itself
    std::vector<std::string> members_;     // or else that of this member
    std::span<Stmt const *const> parents_; // of the use that is looked at, the nearest last
    Place const *place_ = nullptr;         // if it is known what the size is of
    Changes *changes_ = nullptr;           // then set as well

    // a structured binding of a reference is a reference too, although its type does not say so
    static QualType typeOf(ValueDecl const *variable) {
        QualType const type = variable->getType();
        auto const *binding = dyn_cast<BindingDecl>(variable);
        bool const isReference = binding && binding->getDecomposedDecl()->getType()->isReferenceType();
        return isReference && !type->isReferenceType() ? variable->getASTContext().getLValueReferenceType(type) : type;
    }

    static bool isAsciiIdentifier(char c) { return isAsciiIdentifierContinue(c); }

    // the part of the variable that is looked at, while following an expression from the variable outwards
    struct Part {
        std::vector<std::string> members = {};
        bool isKnown = true;                 // whether `members` is all there is to know
        bool isBehind = false;               // behind a pointer
        bool isElement = false;              // of a standard container
        bool isPointer = false;              // `this`: a pointer to all of it
        std::vector<std::string> steps = {}; // see Place
        bool isInUnion = false;
    };

    static bool isMember(std::string_view step) { return step != "[]" && step != "*"; }

    // Whether nothing that is done with `part` changes what is stored at the place: it is an element of the container,
    // or it is in another member of the same object. A pointer in that member can lead back to the place. `type`: that
    // of the part.
    bool isBesidePlace(Part const &part, QualType type) const {
        if (!place_ || part.isInUnion)
            return false;
        auto const [mine, other] = std::ranges::mismatch(place_->steps, part.steps);
        if (other == part.steps.end())
            return false;
        if (mine == place_->steps.end())
            return place_->isContainer && *other == "[]";
        bool const isPointer = type->isPointerType() && type->getPointeeType()->isRecordType();
        return isMember(*mine) && isMember(*other) && !isPointer &&
               std::ranges::find(other, part.steps.end(), "*") == part.steps.end();
    }

    // whether a member function of a standard class only reads a size, or cannot add elements to the container
    bool isHarmlessCall(CXXMethodDecl const *method, Part const &part) const {
        if (!place_ || !method || !method->getParent()->isInStdNamespace())
            return false;
        return isOneOf(method, {"size", "length", "empty"}) ||
               (place_->isContainer && part.steps == place_->steps &&
                isOneOf(method, {"begin", "end", "cbegin", "cend", "rbegin", "rend", "data", "clear", "pop_back",
                                 "sort", "find", "lower_bound", "upper_bound", "equal_range", "reserve"}));
    }

    // whether the variable may move to another element
    bool mayMove() const { return place_ ? place_->isCursor : subject_ == Subject::container && isIterator(); }

    bool isIterator() const {
        return isVariable_ && (type_->isPointerType() || (type_->isRecordType() && !isContainer(type_)));
    }

    // a member next to the one that the size is about
    bool isElsewhere(Part const &part) const {
        auto const [mine, other] = std::ranges::mismatch(members_, part.members);
        return part.isKnown && mine != members_.end() && other != part.members.end();
    }

    // Whether the function may write through a reference or pointer to a constant of this type after all. An object can
    // be written through a reference to a part of it.
    bool isCastAway(QualType type) const {
        if (!castAway_)
            findCastAway(function_, castAway_.emplace());
        type = type.getCanonicalType().getUnqualifiedType();
        return std::ranges::any_of(
            *castAway_, [&](QualType other) { return other.isNull() || other == type || !type->isArithmeticType(); });
    }

    // whether nothing can be done with a value of this type, or with a constant reference to one, that changes the size
    bool isHarmless(QualType type) const {
        if (type->isDependentType())
            return false;
        if (subject_ == Subject::content)
            return isConstantAllTheWay(type) && (type->isArithmeticType() || !isCastAway(type));
        auto const *record = type->getAsCXXRecordDecl();
        return !record || (record->hasDefinition() && !record->hasMutableFields());
    }

    // whether nothing can be written through the member that the size is about, if the object is constant
    bool isConstantMember(QualType object) const {
        auto const *record = object->getAsCXXRecordDecl();
        return record && !members_.empty() && std::ranges::any_of(record->fields(), [&](FieldDecl const *field) {
                   return field->getName() == members_.front() && !field->isMutable() &&
                          isConstantAllTheWay(field->getType());
               });
    }

    // whether the size is safe whatever is done with `e`; `parents` are the ones around it
    bool isSafe(Expr const *e, Part const &part, std::size_t parents) const {
        if (part.isPointer) {
            QualType const object = e->getType()->getPointeeType();
            if (object.isNull()) // no longer `this`, but for example an element of a base class
                return false;
            while (parents > 0 && isa<ParenExpr, ImplicitCastExpr>(parents_[parents - 1]))
                --parents;
            bool const isCast = parents > 0 && isa<ExplicitCastExpr>(parents_[parents - 1]) &&
                                !isa<CXXStaticCastExpr>(parents_[parents - 1]); // which keeps a `const`
            return !isCast && object.isConstQualified() && (isHarmless(object) || isConstantMember(object)) &&
                   !isCastAway(object);
        }
        if (isElsewhere(part) || isBesidePlace(part, e->getType()))
            return true;
        if (subject_ == Subject::number && part.isBehind)
            return true;
        if (subject_ == Subject::container && (part.isBehind || part.isElement))
            return true;
        while (parents > 0 && isa<ParenExpr, ImplicitCastExpr>(parents_[parents - 1]))
            --parents;
        bool const isCast = parents > 0 && isa<ExplicitCastExpr>(parents_[parents - 1]); // can remove a `const`
        if (!e->isGLValue())
            return isHarmless(e->getType()) && !(isCast && e->getType()->isPointerType());
        bool const isKept =
            isHarmless(e->getType()) || (place_ && part.steps.empty() && isConstantMember(e->getType()));
        return e->getType().isConstQualified() && !isCast && isKept && !isCastAway(e->getType());
    }

    // Whether the use `e` of the variable leaves the size alone: follow what becomes of it.
    bool isRead(Expr const *e) const {
        Part part;
        part.isPointer = isa<CXXThisExpr>(e);
        for (std::size_t i = parents_.size();; --i) {
            if (isSafe(e, part, i))
                return true;
            if (i == 0)
                return false;
            Stmt const *parent = parents_[i - 1];
            if (isa<CompoundStmt>(parent)) // not used
                return true;
            if (auto const *loop = dyn_cast<CXXForRangeStmt>(parent))
                return isReadByLoop(loop, e, part);
            auto const *outer = dyn_cast<Expr>(parent);
            if (!outer)
                return false;
            if (auto const *member = dyn_cast<MemberExpr>(outer)) {
                auto const *field = dyn_cast<FieldDecl>(member->getMemberDecl());
                if (!field) {
                    auto const *call = i > 1 ? dyn_cast<CXXMemberCallExpr>(parents_[i - 2]) : nullptr;
                    if (member->isArrow() && !part.isPointer)
                        part.steps.emplace_back("*");
                    if (call && isHarmlessCall(call->getMethodDecl(), part))
                        return true;
                    if (!call || !onlySelects(call->getMethodDecl()))
                        return false;
                    if (isOneOf(call->getMethodDecl(), {"at", "front", "back"}))
                        part.steps.emplace_back("[]");
                    else if (isOneOf(call->getMethodDecl(), {"value"}))
                        part.steps.emplace_back("*");
                    part.isElement = true;
                    e = call;
                    --i;
                    continue;
                }
                if (member->isArrow() && !std::exchange(part.isPointer, false)) {
                    part.isBehind = true;
                    part.steps.emplace_back("*");
                }
                part.steps.push_back(field->getNameAsString());
                part.isInUnion = part.isInUnion || field->getParent()->isUnion();
                if (field->getParent()->isUnion() || !field->getIdentifier())
                    part.isKnown = false;
                if (part.isKnown && !part.isBehind && !part.isElement)
                    part.members.push_back(field->getNameAsString());
                part.isKnown = part.isKnown && !part.isBehind && !part.isElement;
            } else if (auto const *call = dyn_cast<CallExpr>(outer)) {
                if (isReadByCall(call, e, part))
                    return true;
                auto const *op = dyn_cast<CXXOperatorCallExpr>(call);
                bool const isAtElement = op && place_ && place_->isCursor && part.steps.empty() &&
                                         llvm::is_contained({OO_Star, OO_Arrow, OO_Subscript}, op->getOperator());
                if (op && op->getArg(0) == e &&
                    (isAtElement || onlySelects(dyn_cast_or_null<CXXMethodDecl>(op->getDirectCallee())))) {
                    part.isElement = true;
                    if (op->getOperator() != OO_Arrow) // which is followed by a member
                        part.steps.emplace_back(op->getOperator() == OO_Star ? "*" : "[]");
                } else if (movedFrom(call) != e) {
                    return false;
                } else if (i > 1 && isTaken(parents_[i - 2], part)) {
                    return true;
                }
            } else if (auto const *unary = dyn_cast<UnaryOperator>(outer)) {
                if (unary->isIncrementDecrementOp())
                    return mayMove() && part.steps.empty();
                if (unary->getOpcode() == UO_AddrOf)
                    return isAddressOfConstant(i - 1);
                if (unary->getOpcode() != UO_Deref)
                    return false;
                if (!std::exchange(part.isPointer, false)) {
                    part.isBehind = true;
                    part.steps.emplace_back("*");
                }
            } else if (auto const *binary = dyn_cast<BinaryOperator>(outer)) {
                if (binary->isAssignmentOp()) // an iterator that moves stays in its container
                    return binary->isCompoundAssignmentOp() && mayMove() && part.steps.empty() && binary->getLHS() == e;
                if (e->isGLValue() && !e->isTypeDependent()) // in a template, it is not known yet that it is read
                    return false;
                if (binary->isComparisonOp() || (binary->isAdditiveOp() && !binary->getType()->isPointerType()))
                    return true;
                if (!binary->isAdditiveOp())
                    return false;
            } else if (isa<ArraySubscriptExpr>(outer)) {
                part.isBehind = true;
                part.steps.emplace_back("[]");
            } else if (auto const *conditional = dyn_cast<ConditionalOperator>(outer)) {
                if (conditional->getCond() == e)
                    return false;
            } else if (auto const *cast = dyn_cast<CastExpr>(outer)) {
                if (cast->getCastKind() == CK_ToVoid)
                    return true;
                if (!isa<ImplicitCastExpr>(cast) || !isKnownCast(cast))
                    return false;
            } else if (isReadBySpan(outer, part) || (place_ && place_->isElement && isa<CXXConstructExpr>(outer) &&
                                                     e->getType().isConstQualified())) {
                return true; // what is written through a pointer in a copy is written by another name
            } else if (!isa<ParenExpr, FullExpr, MaterializeTemporaryExpr, CXXBindTemporaryExpr>(outer)) {
                return false;
            }
            e = outer;
        }
    }

    bool isKnownCast(CastExpr const *cast) const {
        switch (cast->getCastKind()) {
        case CK_LValueToRValue:
        case CK_NoOp:
        case CK_DerivedToBase:
        case CK_UncheckedDerivedToBase:
            return true;
        case CK_ArrayToPointerDecay:
            return subject_ == Subject::content;
        default:
            return false;
        }
    }

    // whether `user` is known to take the elements of the container that is moved to it, and to give none back
    bool isTaken(Stmt const *user, Part const &part) const {
        auto const *call = dyn_cast<CXXMemberCallExpr>(user);
        auto const *construct = dyn_cast<CXXConstructExpr>(user);
        auto const *method = call ? call->getMethodDecl() : construct ? construct->getConstructor() : nullptr;
        return place_ && place_->isContainer && part.steps == place_->steps && method &&
               method->getParent()->isInStdNamespace() && !isOneOf(method, {"swap"}) && !method->isOverloadedOperator();
    }

    // whether a loop over `e` only reads its elements, if they matter
    bool isReadByLoop(CXXForRangeStmt const *loop, Expr const *e, Part part) const {
        QualType walked = e->getType();
        if (auto const *member = walkedMember(walked->getAsCXXRecordDecl())) {
            part.steps.push_back(member->getNameAsString());
            walked = member->getType();
        }
        part.steps.emplace_back("[]");
        if (isBesidePlace(part, loop->getLoopVariable()->getType().getNonReferenceType()))
            return true;
        if (subject_ == Subject::container)
            return true;
        auto const *record = walked->getAsCXXRecordDecl();
        QualType const element = loop->getLoopVariable()->getType();
        return (walked->isArrayType() || (record && record->isInStdNamespace())) &&
               (!element->isReferenceType() || element->getPointeeType().isConstQualified()) &&
               isHarmless(element.getNonReferenceType()) &&
               !(element->isReferenceType() && isCastAway(element->getPointeeType()));
    }

    // whether the address that is taken by parent `i` is only used as that of a constant
    bool isAddressOfConstant(std::size_t i) const {
        while (i > 0 && isa<ParenExpr>(parents_[i - 1]))
            --i;
        auto const *cast = i > 0 ? dyn_cast<ImplicitCastExpr>(parents_[i - 1]) : nullptr;
        if (!cast || cast->getCastKind() != CK_NoOp || !cast->getType()->isPointerType())
            return false;
        QualType const pointee = cast->getType()->getPointeeType();
        for (--i; i > 0 && isa<ParenExpr>(parents_[i - 1]);)
            --i;
        return pointee.isConstQualified() && isHarmless(pointee) && !isCastAway(pointee) &&
               !(i > 0 && isa<ExplicitCastExpr>(parents_[i - 1]));
    }

    // whether `call` takes `e` without changing the size
    bool isReadByCall(CallExpr const *call, Expr const *e, Part const &part) const {
        if (mayMove() && (!place_ || isa<DeclRefExpr>(e->IgnoreParenImpCasts()))) {
            auto const *op = dyn_cast<CXXOperatorCallExpr>(call);
            if (op && place_ && op->isComparisonOp())
                return true;
            if (op && op->getArg(0) == e)
                return op->getOperator() == OO_PlusPlus || op->getOperator() == OO_MinusMinus ||
                       op->getOperator() == OO_PlusEqual || op->getOperator() == OO_MinusEqual;
            if (movedFrom(call) == e) // moving from an iterator is copying it
                return true;
            auto const *callee = call->getDirectCallee();
            return callee && callee->isInStdNamespace() && isOneOf(callee, {"advance"});
        }
        if (isRangeAccess(call, e, part) || isReadByView(call, e, part) || isReadByFunction(call, e, part))
            return true;
        auto const *member = dyn_cast<CXXMemberCallExpr>(call);
        return member && isHarmless(e->getType()) && copiesIntoElement(member->getMethodDecl());
    }

    // Whether the function that `call` calls leaves the size alone, for an element that is given to it. A function that
    // is not visible is taken to do so: the result is incomplete already.
    bool isReadByFunction(CallExpr const *call, Expr const *e, Part const &part) const {
        if (!place_ || !place_->isElement || call->isTypeDependent())
            return place_ && place_->isElement;
        auto const *callee = call->getDirectCallee();
        auto const *method = dyn_cast_or_null<CXXMethodDecl>(callee);
        auto const [mine, other] = std::ranges::mismatch(place_->steps, part.steps);
        if (!callee || callee->isInStdNamespace() ||
            (method && (method->isVirtual() || isa<CXXOperatorCallExpr>(call))) || other != part.steps.end())
            return false;
        FunctionDecl const *def = nullptr;
        if (!callee->hasBody(def))
            return true;
        unsigned index = 0;
        while (index < call->getNumArgs() && call->getArg(index) != e)
            ++index;
        return index < def->getNumParams() && !changes_->mayChange(Place{.variable = def->getParamDecl(index),
                                                                         .steps = {mine, place_->steps.end()},
                                                                         .isContainer = place_->isContainer,
                                                                         .isElement = true},
                                                                   def->getBody(), def->getBody());
    }

    // whether `part` is the container of which the number of elements matters
    bool isContainerItself(Part const &part) const {
        return place_ && place_->isContainer && place_->steps == part.steps;
    }

    // Whether `call` makes a view of the standard library, which copies the numbers that it is given, such as the ends
    // of `iota`. Through a view of a container, only the elements can be written.
    bool isReadByView(CallExpr const *call, Expr const *e, Part const &part) const {
        auto const *op = dyn_cast<CXXOperatorCallExpr>(call);
        if (op && op->getOperator() == OO_Pipe)
            return isContainerItself(part) && op->getArg(0) == e && isStandardView(op->getArg(1));
        return op && place_ && op->getOperator() == OO_Call && op->getArg(0) != e && isStandardView(op->getArg(0)) &&
               e->getType()->isArithmeticType();
    }

    // the same for a `std::span` of the container
    bool isReadBySpan(Expr const *made, Part const &part) const {
        auto const *construct = dyn_cast<CXXConstructExpr>(made);
        auto const *record = construct ? construct->getConstructor()->getParent() : nullptr;
        return record && record->isInStdNamespace() && isOneOf(record, {"span"}) && isContainerItself(part);
    }

    // whether `e` is `std::views::x` or `std::views::x(...)`
    static bool isStandardView(Expr const *e) {
        e = e->IgnoreImplicit()->IgnoreParenImpCasts();
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(e); op && op->getOperator() == OO_Call)
            e = op->getArg(0)->IgnoreParenImpCasts();
        auto const *ref = dyn_cast<DeclRefExpr>(e);
        bool isInViews = false;
        for (auto const *dc = ref ? ref->getDecl()->getDeclContext() : nullptr; dc; dc = dc->getParent()) {
            auto const *space = dyn_cast<NamespaceDecl>(dc);
            isInViews = isInViews || (space && isOneOf(space, {"views"}));
            if (dc->isStdNamespace())
                return isInViews;
        }
        return false;
    }

    // Whether `call` is to a standard function that takes any range, but can only read or write its elements:
    // `std::ranges::size(v)`, `std::begin(v)`, `std::ranges::sort(v)`.
    bool isRangeAccess(CallExpr const *call, Expr const *e, Part const &part) const {
        NamedDecl const *callee = call->getDirectCallee();
        bool isInRanges = false;
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(call); op && op->getOperator() == OO_Call) {
            auto const *object = dyn_cast<DeclRefExpr>(op->getArg(0)->IgnoreParenImpCasts());
            callee = object && op->getArg(0) != e ? object->getDecl() : nullptr;
            for (auto const *dc = callee ? callee->getDeclContext() : nullptr; dc; dc = dc->getParent())
                if (auto const *space = dyn_cast<NamespaceDecl>(dc); space && isOneOf(space, {"ranges"}))
                    isInRanges = isInRanges || space->isInStdNamespace();
        }
        if (!callee || !(isInRanges || callee->isInStdNamespace()) || isa<CXXMethodDecl>(callee))
            return false;
        if (isOneOf(callee, {"size", "ssize", "empty"}))
            return true;
        return (subject_ == Subject::container || isContainerItself(part)) &&
               (isInRanges ? !isOneOf(callee, {"swap"}) : isOneOf(callee, {"begin", "end", "data"}));
    }

    // Whether the arguments of a member function of a standard container are only copied into a new element. That is so
    // for numbers and for the arguments of a thread; the constructor of another type can do anything with them.
    static bool copiesIntoElement(CXXMethodDecl const *method) {
        auto const *container = method ? dyn_cast<ClassTemplateSpecializationDecl>(method->getParent()) : nullptr;
        if (!container || !container->isInStdNamespace() || !isOneOf(container, {"vector", "deque", "list"}) ||
            !isOneOf(method, {"emplace", "emplace_back", "emplace_front"}))
            return false;
        QualType const element = container->getTemplateArgs().get(0).getAsType();
        auto const *record = element->getAsCXXRecordDecl();
        return element->isArithmeticType() ||
               (record && record->isInStdNamespace() && isOneOf(record, {"thread", "jthread"}));
    }

    // whether a member function of a standard class gives access to elements, and does nothing else
    static bool onlySelects(CXXMethodDecl const *method) {
        if (!method || !method->getParent()->isInStdNamespace())
            return false;
        switch (method->getOverloadedOperator()) {
        case OO_Subscript:
        case OO_Arrow:
        case OO_Star:
            return true;
        default:
            return isOneOf(method, {"begin", "end", "rbegin", "rend", "data", "at", "front", "back", "get", "value"});
        }
    }
};

} // namespace

// Whether `size`, which depends on `variable`, may differ in `body` from what it is at the start of it. If that is not
// the whole body of a function, `function` is. Without `variable`, `size` is a number in the current object.
export bool mayChange(Symbol const &size, ValueDecl const *variable, Stmt const *body, Stmt const *function = nullptr) {
    return !Uses{size, variable, function ? function : body}.areReads(body);
}

bool Changes::mayChange(Place const &place, Stmt const *body, Stmt const *function, Stmt const *except) {
    // until it is known: a function that calls itself may change it
    auto const [found, isNew] = found_.try_emplace({body, function, except, place}, true);
    if (isNew) {
        Uses uses{place, function, codeOf(function).castAway, *this};
        auto const &all = codeOf(body).uses;
        auto const used = all.find(place.variable);
        found->second =
            used != all.end() && !std::ranges::all_of(used->second, [&](Code::Use const &use) {
                return (except && std::ranges::contains(use.parents, except)) || uses.isRead(use.what, use.parents);
            });
    }
    return found->second;
}

namespace {

// whether an object of this type that is made from iterators of type `iterator` only has copies of them
bool holdsCopies(QualType type, QualType iterator) {
    if (ASTContext::hasSameUnqualifiedType(type, iterator))
        return true;
    auto const *record = dyn_cast_or_null<ClassTemplateSpecializationDecl>(type->getAsCXXRecordDecl());
    return record && record->isInStdNamespace() && isOneOf(record, {"pair", "optional"}) &&
           std::ranges::all_of(record->getTemplateArgs().asArray(), [&](TemplateArgument const &held) {
               return held.getAsType()->isArithmeticType() || holdsCopies(held.getAsType(), iterator);
           });
}

// whether `call` only copies its arguments, which are iterators of type `iterator`, or moves them in their container
bool keepsInside(CallExpr const *call, QualType iterator) {
    auto const *callee = call->getDirectCallee();
    if (auto const *method = dyn_cast_or_null<CXXMethodDecl>(callee)) {
        auto const *container = dyn_cast<ClassTemplateSpecializationDecl>(method->getParent());
        return container && container->isInStdNamespace() && isOneOf(container, {"vector", "deque", "list"}) &&
               isOneOf(method, {"emplace", "emplace_back", "emplace_front"}) &&
               holdsCopies(container->getTemplateArgs()[0].getAsType(), iterator);
    }
    return callee && callee->isInStdNamespace() && isOneOf(callee, {"advance", "make_pair", "make_tuple"});
}

// See Changes::mayLeave. This lists what is safe: as long as an expression is the iterator itself, and not a copy or a
// constant, what is around it can send it anywhere.
bool staysInside(Code::Use const &use, llvm::function_ref<bool(Expr const *)> leadsBack) {
    Expr const *e = use.what;
    QualType const type = e->getType();
    for (auto const *parent : use.parents | std::views::reverse) {
        if (!e->isGLValue() || e->getType().isConstQualified())
            return true;
        auto const *outer = dyn_cast<Expr>(parent);
        if (!outer) // the value is not used
            return isa<CompoundStmt, IfStmt, ForStmt, WhileStmt, DoStmt, SwitchCase, LabelStmt>(parent);
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(outer)) {
            auto const kind = op->getOperator();
            if (op->isComparisonOp() || llvm::is_contained({OO_Star, OO_Arrow, OO_Subscript}, kind))
                return true;
            if (kind == OO_Equal && op->getArg(0) != e) // `g = std::move(it)`, which copies it
                return ASTContext::hasSameUnqualifiedType(op->getArg(0)->getType(), type);
            bool const isStep = llvm::is_contained({OO_PlusPlus, OO_MinusMinus, OO_PlusEqual, OO_MinusEqual}, kind);
            if (op->getArg(0) != e || !(isStep || (kind == OO_Equal && leadsBack(op->getArg(1)))))
                return false;
        } else if (auto const *binary = dyn_cast<BinaryOperator>(outer)) {
            if (binary->getOpcode() == BO_Comma && binary->getLHS() == e)
                return true;
            if (binary->isAssignmentOp() && !binary->isCompoundAssignmentOp() && !leadsBack(binary->getRHS()))
                return false;
        } else if (auto const *unary = dyn_cast<UnaryOperator>(outer)) {
            if (!unary->isIncrementDecrementOp())
                return false;
        } else if (auto const *call = dyn_cast<CallExpr>(outer)) {
            if (keepsInside(call, type))
                return true;
            if (movedFrom(call) != e)
                return false;
        } else if (isa<CXXConstructExpr>(outer)) {
            return holdsCopies(outer->getType(), type);
        } else if (!isa<ParenExpr, ImplicitCastExpr, FullExpr, ConditionalOperator>(outer)) {
            return false;
        }
        e = outer;
    }
    return true;
}

} // namespace

namespace {

// whether what is written through an object of this type can change how many elements a container has
bool canReach(QualType type, bool numbers) {
    while (type->isReferenceType() || type->isPointerType())
        type = type->getPointeeType();
    if (type->isScalarType())
        return numbers;
    auto const *record = type->getAsCXXRecordDecl();
    return !record || !record->isLambda() || std::ranges::any_of(record->fields(), [&](FieldDecl const *field) {
        return canReach(field->getType(), numbers);
    });
}

} // namespace

// what `*it` is for an iterator, pointer or array of this type, or null
export QualType elementType(QualType type) {
    if (type->isArrayType())
        return type->getAsArrayTypeUnsafe()->getElementType();
    if (type->isPointerType())
        return type->getPointeeType();
    auto const *record = type->getAsCXXRecordDecl();
    if (!record || !record->hasDefinition())
        return {};
    auto const name = record->getASTContext().DeclarationNames.getCXXOperatorName(OO_Star);
    for (auto const *decl : record->lookup(name))
        if (auto const *method = dyn_cast<CXXMethodDecl>(decl);
            method && method->getNumParams() == 0 && !method->getReturnType()->isUndeducedType())
            return method->getReturnType().getNonReferenceType();
    return {};
}

// Whether the use of an iterator or pointer only moves, copies or compares it, or reads the element that it is at. What
// it is copied to is a variable too, which is looked at by itself.
bool Changes::onlyReadsElements(Code::Use const &use, Stmt const *function, bool numbers) {
    auto const *variable = usedVariable(use.what);
    Expr const *e = use.what;
    std::size_t i = use.parents.size();
    if (isContainer(variable->getType().getNonReferenceType())) { // `v.begin()` is an iterator, `v.size()` a number
        auto const *member = i > 1 ? dyn_cast<MemberExpr>(use.parents[i - 1]) : nullptr;
        if (i > 2 && isa<ImplicitCastExpr>(use.parents[i - 1])) { // to a constant
            member = dyn_cast<MemberExpr>(use.parents[i - 2]);
            --i;
        }
        auto const *call = member ? dyn_cast<CXXMemberCallExpr>(use.parents[i - 2]) : nullptr;
        auto const *method = call ? call->getMethodDecl() : nullptr;
        if (!method || !method->getParent()->isInStdNamespace())
            return false;
        if (isOneOf(method, {"size", "empty"}))
            return true;
        if (!isOneOf(method, {"begin", "end", "cbegin", "cend", "rbegin", "rend", "crbegin", "crend", "data"}))
            return false;
        e = call;
        i -= 2;
    }
    for (; i > 0; --i) {
        auto const *outer = dyn_cast<Expr>(use.parents[i - 1]);
        if (!outer) {
            auto const *decls = dyn_cast<DeclStmt>(use.parents[i - 1]); // another name for the iterator itself
            return !decls || std::ranges::none_of(decls->decls(), [](Decl const *decl) {
                auto const *made = dyn_cast<VarDecl>(decl);
                return made && made->getType()->isReferenceType();
            });
        }
        bool isElement = isa<ArraySubscriptExpr>(outer);
        if (auto const *unary = dyn_cast<UnaryOperator>(outer)) {
            isElement = unary->getOpcode() == UO_Deref;
            if (!isElement && !unary->isIncrementDecrementOp())
                return unary->getOpcode() == UO_LNot;
        } else if (auto const *member = dyn_cast<MemberExpr>(outer)) {
            if (!member->isArrow())
                return false;
            Place const place{.variable = variable, .isElement = true};
            return Uses{place, function, codeOf(function).castAway, *this}.isRead(
                outer, {use.parents.begin(), use.parents.begin() + static_cast<std::ptrdiff_t>(i - 1)});
        } else if (auto const *op = dyn_cast<CXXOperatorCallExpr>(outer)) {
            auto const kind = op->getOperator();
            if (op->isComparisonOp())
                return true;
            isElement = op->getArg(0) == e && llvm::is_contained({OO_Star, OO_Arrow, OO_Subscript}, kind);
            if (!isElement &&
                !llvm::is_contained(
                    {OO_PlusPlus, OO_MinusMinus, OO_PlusEqual, OO_MinusEqual, OO_Plus, OO_Minus, OO_Equal}, kind))
                return false;
        } else if (auto const *call = dyn_cast<CallExpr>(outer)) {
            auto const *callee = call->getDirectCallee();
            FunctionDecl const *def = nullptr;
            if (callee && callee->isInStdNamespace() &&
                isOneOf(callee, {"next", "prev", "distance", "advance", "move", "begin", "end"})) {
                e = outer;
                continue;
            }
            auto const *method = dyn_cast_or_null<CXXMethodDecl>(callee);
            return callee && !callee->isInStdNamespace() && !(method && method->isVirtual()) && callee->hasBody(def) &&
                   !mayChangeElements(def->getBody(), def->getBody(), numbers);
        } else if (auto const *binary = dyn_cast<BinaryOperator>(outer)) {
            if (binary->isComparisonOp() || binary->isLogicalOp())
                return true;
        } else if (!isa<ParenExpr, ImplicitCastExpr, FullExpr, ConditionalOperator, CXXConstructExpr,
                        MaterializeTemporaryExpr, CXXBindTemporaryExpr>(outer)) {
            return false;
        }
        if (isElement) {
            Place const place{.variable = variable, .isElement = true};
            return Uses{place, function, codeOf(function).castAway, *this}.isRead(
                outer, {use.parents.begin(), use.parents.begin() + static_cast<std::ptrdiff_t>(i - 1)});
        }
        e = outer;
    }
    return true;
}

// whether a function that `s` calls, and of which the body is known, may change elements: also those in a global
// variable
bool Changes::callsChange(Stmt const *s, bool numbers) {
    if (!s)
        return false;
    FunctionDecl const *callee = nullptr;
    if (auto const *call = dyn_cast<CallExpr>(s))
        callee = call->getDirectCallee();
    else if (auto const *construct = dyn_cast<CXXConstructExpr>(s))
        callee = construct->getConstructor();
    // what is done with something that a function gives access to is not followed
    QualType const result = callee ? callee->getReturnType() : QualType{};
    // the operators of some iterators are not in `std`
    bool const isLibrary =
        callee && (callee->isInStdNamespace() ||
                   callee->getASTContext().getSourceManager().isInSystemHeader(callee->getLocation()));
    if (callee && !isLibrary && (result->isReferenceType() || result->isPointerType()) &&
        !result->getPointeeType().isConstQualified() && canReach(result, numbers))
        return true;
    FunctionDecl const *def = nullptr;
    if (callee && !isLibrary && callee->hasBody(def) && !def->isDefaulted() &&
        mayChangeElements(def->getBody(), def->getBody(), numbers))
        return true;
    return std::ranges::any_of(s->children(), [&](Stmt const *child) { return callsChange(child, numbers); });
}

bool Changes::mayChangeElements(Stmt const *body, Stmt const *function, bool numbers) {
    auto const [found, isNew] = changed_.try_emplace({body, numbers}, false); // of a recursion, the rest decides
    if (!isNew)
        return found->second;
    bool const result =
        callsChange(body, numbers) || std::ranges::any_of(codeOf(body).uses, [&](auto const &entry) {
            auto const &[variable, uses] = entry;
            if (isa_and_nonnull<FunctionDecl, EnumConstantDecl>(variable))
                return false;
            QualType const type = variable ? variable->getType() : QualType{};
            // a container that is a parameter has the name of the argument, but another one of this function has its
            // own
            bool const isOwn = variable && !type->isReferenceType() && variable->getType()->isRecordType() &&
                               isConstantAllTheWay(type) && !isa<ParmVarDecl>(variable) && owner(variable);
            if (variable &&
                (!canReach(type, numbers) || isOwn || (!type->isReferenceType() && type->isArithmeticType())))
                return false;
            if (variable && isContainer(type.getNonReferenceType()) &&
                std::ranges::all_of(uses,
                                    [&](Code::Use const &use) { return onlyReadsElements(use, function, numbers); }))
                return false;
            if (variable && !isContainer(type) && !type->isReferenceType() && !elementType(type).isNull())
                return !std::ranges::all_of(
                    uses, [&](Code::Use const &use) { return onlyReadsElements(use, function, numbers); });
            return mayChange(Place{.variable = variable}, body, function);
        });
    changed_[{body, numbers}] = result;
    return result;
}

bool Changes::mayLeave(VarDecl const *variable, Stmt const *body, llvm::function_ref<bool(Expr const *)> leadsBack) {
    auto const &code = codeOf(body);
    QualType const type = variable->getType().getNonReferenceType().getCanonicalType().getUnqualifiedType();
    if (std::ranges::any_of(code.castAway, [&](QualType other) { return other.isNull() || other == type; }))
        return true;
    auto const used = code.uses.find(variable);
    return used != code.uses.end() &&
           !std::ranges::all_of(used->second, [&](Code::Use const &use) { return staysInside(use, leadsBack); });
}

namespace {

// where the value of a parameter is read, and the bodies of lambdas that have a copy of it
struct Reads {
    std::set<SourceLocation> places = {};
    std::vector<SourceRange> copies = {};

    // Adds what is in `s`. Returns whether nothing else is seen to be done with the parameter.
    bool add(Stmt const *s, ParmVarDecl const *parameter) {
        if (!s)
            return true;
        if (auto const *lambda = dyn_cast<LambdaExpr>(s)) {
            for (auto const &capture : lambda->explicit_captures())
                if (capture.getCaptureKind() == LCK_ByCopy && capture.getCapturedVar() == parameter) {
                    places.insert(capture.getLocation());
                    copies.push_back(lambda->getCompoundStmtBody()->getSourceRange());
                }
            return true;
        }
        auto const refersTo = [&](Stmt const *e) {
            auto const *ref = dyn_cast<DeclRefExpr>(e);
            return ref && ref->getDecl() == parameter;
        };
        if (auto const *cast = dyn_cast<ImplicitCastExpr>(s); cast && cast->getCastKind() == CK_LValueToRValue)
            if (auto const *read = cast->getSubExpr()->IgnoreParens(); refersTo(read)) {
                places.insert(read->getBeginLoc());
                return true;
            }
        return !refersTo(s) &&
               std::ranges::all_of(s->children(), [&](Stmt const *child) { return add(child, parameter); });
    }
};

} // namespace

// Where a function reads `parameter`, which it gets by value; nothing if it may do anything else with it. The text of
// the function decides that: a mention that is not found in the code as a read can do anything, and so can a macro.
// What a lambda does with a copy of its own is left out.
export std::set<SourceLocation> readsOf(ParmVarDecl const *parameter) {
    auto const *function = dyn_cast<FunctionDecl>(parameter->getDeclContext());
    if (!function || isa<CXXConstructorDecl>(function) || !function->doesThisDeclarationHaveABody() ||
        function->getBeginLoc().isMacroID())
        return {};
    auto const *body = dyn_cast<CompoundStmt>(function->getBody()); // that of a coroutine is another statement
    Reads reads{.places = {parameter->getLocation()}};
    if (!body || !reads.add(body, parameter))
        return {};
    ASTContext const &ctx = function->getASTContext();
    auto const &sources = ctx.getSourceManager();
    for (SourceLocation place = function->getBeginLoc(); place != function->getEndLoc();) {
        auto const token = Lexer::findNextToken(place, sources, ctx.getLangOpts());
        if (!token || token->isOneOf(tok::eof, tok::hash))
            return {};
        place = token->getLocation();
        if (!token->is(tok::raw_identifier))
            continue;
        if (token->needsCleaning() || token->hasUCN() || ctx.Idents.get(token->getRawIdentifier()).hadMacroDefinition())
            return {};
        if (token->getRawIdentifier() == parameter->getName() && !reads.places.contains(place) &&
            std::ranges::none_of(reads.copies, [&](SourceRange copy) { return copy.fullyContains(place); }))
            return {};
    }
    return std::move(reads.places);
}

} // namespace csa
