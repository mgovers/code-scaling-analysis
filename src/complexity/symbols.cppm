// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// How sizes are named: source expressions printed and shortened to readable symbols.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/PrettyPrinter.h"
#include "clang/AST/Stmt.h"
#include "clang/Basic/SourceManager.h"
#include "llvm/Support/raw_ostream.h"

#include <cctype>
#include <cstddef>
#include <format>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

export module csa.symbols;

import csa.polynomial;

using namespace clang;

namespace csa {

namespace {

bool isIdentifierChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// the position just past the bracket that closes the one at `open` (`<>`, `()`, `[]` or `{}`), or npos
std::size_t closing(std::string_view text, std::size_t open) {
    char const o = text[open];
    char const c = o == '<' ? '>' : o == '(' ? ')' : o == '[' ? ']' : '}';
    int depth = 0;
    for (std::size_t i = open; i < text.size(); ++i) {
        if (o == '<' && text[i] == '>' && i > 0 && text[i - 1] == '-')
            continue; // `->`
        if (text[i] == o)
            ++depth;
        else if (text[i] == c && --depth == 0)
            return i + 1;
    }
    return std::string_view::npos;
}

// The short name of a type as printed: no cv-qualifiers, pointers, references, template arguments or namespaces.
// Boost Graph Library iterator types are named after what they iterate (`csr_out_edge_iterator<...>` ->
// `out_edges`).
std::string shortTypeName(std::string_view type) {
    std::string bare;
    for (std::size_t i = 0; i < type.size(); ++i) {
        if (type[i] == '<') {
            std::size_t const end = closing(type, i);
            if (end == std::string_view::npos)
                break;
            i = end - 1;
        } else {
            bare += type[i];
        }
    }
    if (auto const scope = bare.rfind("::"); scope != std::string::npos)
        bare.erase(0, scope + 2);
    std::erase_if(bare, [](char c) { return c == '*' || c == '&'; });
    for (std::string_view const cv : {"const ", "volatile ", " const", " volatile"})
        for (std::size_t pos = 0; (pos = bare.find(cv)) != std::string::npos;)
            bare.erase(pos, cv.size());
    while (!bare.empty() && bare.back() == ' ')
        bare.pop_back();
    while (!bare.empty() && bare.front() == ' ')
        bare.erase(0, 1);
    static std::map<std::string, std::string, std::less<>> const graphIterators = {
        {"csr_out_edge_iterator", "out_edges"},
        {"csr_in_edge_iterator", "in_edges"},
        {"csr_edge_iterator", "edges"},
        {"out_edge_iter", "out_edges"},
        {"in_edge_iter", "in_edges"},
        {"adj_list_edge_iterator", "edges"},
        {"adjacency_iterator", "adjacent_vertices"},
        {"inv_adjacency_iterator", "inv_adjacent_vertices"},
        {"vertex_iterator", "vertices"},
        {"edge_iterator", "edges"},
        {"out_edge_iterator", "out_edges"},
        {"in_edge_iterator", "in_edges"},
    };
    if (auto const it = graphIterators.find(bare); it != graphIterators.end())
        return it->second;
    return bare;
}

// Casts and template arguments are noise in a size symbol: `static_cast<T>(e)` is `e`, and a CRTP downcast of
// `this` (`*static_cast<Derived const *>(this)`) is named after the type. A template-id (`name<args>`) loses its
// arguments, and library namespaces (`boost::`, `detail::`, `iterators::`) their qualification.
std::string simplifyTypes(std::string text) {
    for (std::string_view const cast : {"static_cast<", "const_cast<", "reinterpret_cast<", "dynamic_cast<"}) {
        for (std::size_t pos = 0; (pos = text.find(cast)) != std::string::npos;) {
            std::size_t const typeOpen = pos + cast.size() - 1;
            std::size_t const typeEnd = closing(text, typeOpen);
            if (typeEnd == std::string::npos || typeEnd >= text.size() || text[typeEnd] != '(')
                break;
            std::size_t const argEnd = closing(text, typeEnd);
            if (argEnd == std::string::npos)
                break;
            std::string const type = text.substr(typeOpen + 1, typeEnd - typeOpen - 2);
            std::string arg = text.substr(typeEnd + 1, argEnd - typeEnd - 2);
            std::size_t from = pos;
            if (arg == "this" || arg == "*this") {
                arg = shortTypeName(type);
                if (from > 0 && text[from - 1] == '*') // dereferenced downcast pointer: the object itself
                    --from;
            } else if (from > 0 && text[from - 1] == '*' && arg.starts_with('&')) {
                --from; // *static_cast<T *>(&x) is x
                arg.erase(0, 1);
            }
            text.replace(from, argEnd - from, arg);
        }
    }
    // template arguments: `<` directly after a name, with a matching `>`
    for (std::size_t pos = 0; (pos = text.find('<', pos)) != std::string::npos;) {
        std::size_t const end = pos > 0 && isIdentifierChar(text[pos - 1]) ? closing(text, pos) : std::string::npos;
        if (end == std::string::npos) {
            ++pos;
            continue;
        }
        text.erase(pos, end - pos);
    }
    for (std::string_view const scope : {"boost::", "iterators::", "detail::", "graph_detail::"})
        for (std::size_t pos = 0; (pos = text.find(scope, pos)) != std::string::npos;) {
            if (pos > 0 && isIdentifierChar(text[pos - 1])) {
                ++pos;
                continue;
            }
            text.erase(pos, scope.size());
        }
    return text;
}

// A readable symbol name: `std::` and `this->` noise removed, `v.begin()` spelled as the range `v`,
// casts and template arguments dropped (see simplifyTypes), and the contents of brackets/parentheses/braces
// collapsed (`indptr[i + 1]` -> `indptr[...]`).
std::string normalizeSymbol(std::string text) {
    auto const replaceAll = [&](std::string_view from, std::string_view to) {
        for (std::size_t pos = 0; (pos = text.find(from, pos)) != std::string::npos; pos += to.size())
            text.replace(pos, from.size(), to);
    };
    replaceAll("std::", "");
    replaceAll("this->", "");
    text = simplifyTypes(std::move(text));
    for (std::string_view const suffix : {".begin()", ".end()", ".cbegin()", ".cend()"})
        if (text.size() > suffix.size() && text.ends_with(suffix))
            text.resize(text.size() - suffix.size());
    std::string out;
    int depth = 0;
    for (char const c : text) {
        if (c == '(' || c == '[' || c == '{') {
            if (depth++ == 0) {
                out += c;
                out += "...";
            }
        } else if (c == ')' || c == ']' || c == '}') {
            if (--depth == 0)
                out += c;
        } else if (depth == 0 && (c != ' ' || out.find_first_not_of("*&") != std::string::npos)) {
            // not the space that is printed before an overloaded operator (` *it`, ` a | b`)
            out += c;
        }
    }
    return out;
}

// where `name` occurs in `text` as a whole identifier outside brackets, or npos
std::size_t findIdentifier(std::string_view text, std::string_view name) {
    int depth = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        char const c = text[i];
        depth += (c == '(' || c == '[' || c == '{') - (c == ')' || c == ']' || c == '}');
        bool const starts = i == 0 || (!isIdentifierChar(text[i - 1]) && text[i - 1] != '.' && text[i - 1] != '>');
        if (depth == 0 && starts && text.substr(i).starts_with(name) &&
            (i + name.size() == text.size() || !isIdentifierChar(text[i + name.size()])))
            return i;
    }
    return std::string_view::npos;
}

} // namespace

// The expression that `e` selects something from: `grid` in `grid.nodes[i]`, `*grid` or `grid->begin()`. Null if `e`
// does not select anything.
export Expr const *selectedFrom(Expr const *e) {
    if (auto const *m = dyn_cast<MemberExpr>(e))
        return m->getBase();
    if (auto const *m = dyn_cast<CXXDependentScopeMemberExpr>(e))
        return m->isImplicitAccess() ? nullptr : m->getBase();
    if (auto const *m = dyn_cast<UnresolvedMemberExpr>(e))
        return m->isImplicitAccess() ? nullptr : m->getBase();
    if (auto const *a = dyn_cast<ArraySubscriptExpr>(e))
        return a->getBase();
    if (auto const *u = dyn_cast<UnaryOperator>(e); u && (u->getOpcode() == UO_Deref || u->getOpcode() == UO_AddrOf))
        return u->getSubExpr();
    if (auto const *op = dyn_cast<CXXOperatorCallExpr>(e)) {
        switch (op->getOperator()) {
        case OO_Star:
            return op->getNumArgs() == 1 ? op->getArg(0) : nullptr;
        case OO_Subscript:
        case OO_Arrow:
        case OO_Call:
        case OO_Pipe: // an adaptor on the right of a range
            return op->getArg(0);
        default:
            return nullptr;
        }
    }
    if (auto const *call = dyn_cast<CallExpr>(e)) // a member function
        if (Expr const *callee = call->getCallee()->IgnoreParenImpCasts();
            isa<MemberExpr, CXXDependentScopeMemberExpr, UnresolvedMemberExpr>(callee))
            return selectedFrom(callee);
    return nullptr;
}

// the variable that `e` is, or selects something from (see Name), if any
export ValueDecl const *rootVariable(Expr const *e) {
    while (e) {
        e = e->IgnoreImplicit()->IgnoreParenCasts();
        if (auto const *ref = dyn_cast<DeclRefExpr>(e))
            return isa<VarDecl, BindingDecl>(ref->getDecl()) ? ref->getDecl() : nullptr;
        e = selectedFrom(e);
    }
    return nullptr;
}

// Whether `e` is a variable or the current object, or selects something from it: then its name says where to find it.
// The name of anything else, like the result of a function, is only a description.
export bool isSelection(Expr const *e) {
    while (e) {
        e = e->IgnoreImplicit()->IgnoreParenCasts();
        if (isa<CXXThisExpr>(e))
            return true;
        if (auto const *ref = dyn_cast<DeclRefExpr>(e))
            return isa<VarDecl, BindingDecl>(ref->getDecl());
        if (auto const *m = dyn_cast<CXXDependentScopeMemberExpr>(e); m && m->isImplicitAccess())
            return true;
        e = selectedFrom(e);
    }
    return false;
}

// `x` in `T n = x` and `T n(x)`. Null if there is none, or if it is not known which value `n` gets: in a template that
// is not instantiated, `T n(x, y)` can construct anything, and Clang leaves the list of values as it is, without a
// type. If `x` makes temporary objects, a wrapper that destroys them is around the list, and has no type either.
export Expr const *initialValue(VarDecl const *variable) {
    Expr const *init = variable->getInit();
    if (auto const *list = init ? dyn_cast<ParenListExpr>(init->IgnoreImplicit()) : nullptr)
        init = list->getNumExprs() == 1 && !isa<PackExpansionExpr>(list->getExpr(0)) ? list->getExpr(0) : nullptr;
    return init;
}

// the function that `variable` is a parameter or local variable of, or null
export FunctionDecl const *owner(ValueDecl const *variable) {
    return dyn_cast_or_null<FunctionDecl>(variable->getParentFunctionOrMethod());
}

// whether `inner` is `outer` or a function (a lambda) inside it
export bool isWithin(FunctionDecl const *inner, FunctionDecl const *outer) {
    for (DeclContext const *dc = inner; dc; dc = dc->getParent())
        if (auto const *fd = dyn_cast<FunctionDecl>(dc); fd && fd->getCanonicalDecl() == outer->getCanonicalDecl())
            return true;
    return false;
}

// The index of the argument of `call` for the first parameter of `callee`. The object of `f(i)` is an argument of an
// operator, but only a parameter if it is an explicit one.
export unsigned firstArgument(CallExpr const *call, FunctionDecl const *callee) {
    auto const *method = dyn_cast<CXXMethodDecl>(callee);
    return isa<CXXOperatorCallExpr>(call) && method && !method->isExplicitObjectMemberFunction() ? 1 : 0;
}

// the name of a declaration itself, without template arguments
std::string ownName(NamedDecl const *named) {
    if (auto const *constructor = dyn_cast<CXXConstructorDecl>(named))
        return constructor->getParent()->getNameAsString();
    if (auto const *destructor = dyn_cast<CXXDestructorDecl>(named))
        return "~" + destructor->getParent()->getNameAsString();
    return named->getDeclName().getAsString();
}

// The name of a function as it is in the source code, with all that is around it: the same for all instances of a
// template, and without the line of anything. What has no name is called `(anonymous namespace)` or `(anonymous
// class)`.
export std::string sourceName(FunctionDecl const *fd) {
    std::string name = ownName(fd);
    // The type as written, and of a template: `operator T *`, and not `operator int *`
    FunctionDecl const *written = fd;
    auto const *primary = fd->getPrimaryTemplate() ? fd->getPrimaryTemplate() : fd->getDescribedFunctionTemplate();
    while (primary && primary->getInstantiatedFromMemberTemplate())
        primary = primary->getInstantiatedFromMemberTemplate();
    if (primary)
        written = primary->getTemplatedDecl();
    else if (auto const *pattern = fd->getTemplateInstantiationPattern())
        written = pattern;
    if (auto const *conversion = dyn_cast<CXXConversionDecl>(written))
        name = "operator " + conversion->getConversionType().getAsString(fd->getASTContext().getPrintingPolicy());
    for (auto const *dc = fd->getDeclContext(); dc; dc = dc->getParent()) {
        auto const *around = dyn_cast<NamedDecl>(dc);
        if (!around)
            continue;
        std::string scope = ownName(around);
        if (scope.empty())
            scope = isa<NamespaceDecl>(around) ? "(anonymous namespace)" : "(anonymous class)";
        name.insert(0, scope + "::");
    }
    return name;
}

// The types of the parameters of a function, and for which objects it can be called: what tells overloads apart
export std::string parameterTypes(FunctionDecl const *fd, PrintingPolicy const &policy) {
    std::string types;
    for (auto const *parameter : fd->parameters())
        types += (types.empty() ? "" : ", ") + parameter->getType().getAsString(policy);
    if (fd->isVariadic())
        types += types.empty() ? "..." : ", ...";
    types = "(" + types + ")";
    if (auto const *proto = fd->getType()->getAs<FunctionProtoType>()) {
        if (proto->isConst())
            types += " const";
        if (proto->isVolatile())
            types += " volatile";
        if (proto->getRefQualifier() != RQ_None)
            types += proto->getRefQualifier() == RQ_LValue ? " &" : " &&";
    }
    return types;
}

// The name of a function or variable with its namespaces and classes, and the function that it is local to, but without
// template arguments: `lib::Shape::area`, `apply::callback`. A lambda is `lambda@<line>`.
// `lambda`: gets the class of that lambda, if there is one.
export std::string qualifiedName(NamedDecl const *decl, ASTContext const &ctx, CXXRecordDecl const **lambda = nullptr) {
    auto const lambdaName = [&](CXXRecordDecl const *closure) {
        if (lambda)
            *lambda = closure;
        return "lambda@" + std::to_string(ctx.getSourceManager().getPresumedLineNumber(closure->getBeginLoc()));
    };
    auto const *method = dyn_cast<CXXMethodDecl>(decl);
    if (method && method->getParent()->isLambda())
        return lambdaName(method->getParent());
    std::string name = ownName(decl);
    for (auto const *dc = decl->getDeclContext(); dc; dc = dc->getParent()) {
        if (auto const *around = dyn_cast<CXXRecordDecl>(dc); around && around->isLambda())
            return lambdaName(around) + "::" + name;
        auto const *around = dyn_cast<NamedDecl>(dc);
        auto const *closure = dyn_cast<CXXMethodDecl>(dc);
        if (!around || (closure && closure->getParent()->isLambda()))
            continue;
        if (auto const *space = dyn_cast<NamespaceDecl>(around); space && space->isInline())
            continue;
        if (std::string const scope = ownName(around); !scope.empty())
            name.insert(0, scope + "::");
    }
    return name;
}

// Names sizes after the source expressions they come from (see normalizeSymbol), and keeps track of the variables in
// those names.
export class Symbols {
  public:
    explicit Symbols(ASTContext const &ctx) : ctx_(ctx), pp_(ctx.getPrintingPolicy()) { pp_.SuppressScope = false; }

    std::string print(Stmt const *s) const {
        std::string out;
        llvm::raw_string_ostream os(out);
        if (s)
            s->printPretty(os, nullptr, pp_);
        return normalizeSymbol(std::move(out));
    }

    // Only local variables and parameters are tracked: other names mean the same in every function.
    Name name(Expr const *e) {
        Name result{print(e)};
        if (auto const *root = rootVariable(e)) {
            if (!owner(root))
                return result;
            result.variable = id(root);
            std::string const spelled = root->getNameAsString();
            std::size_t const at = spelled.empty() ? std::string::npos : findIdentifier(result.text, spelled);
            if (at != std::string::npos && result.text.find_first_not_of("*&") == at) {
                result.begin = at;
                result.length = spelled.size();
            }
        } else if (auto const *visible = visibleVariable(e, result.text)) {
            result.variable = id(visible);
        }
        return result;
    }
    Name name(ValueDecl const *variable) { return Name::of(variable->getNameAsString(), id(variable)); }

    // The name of a function or variable that a call is known by, see qualifiedName. A lambda also has its place.
    Name nameOfCallee(NamedDecl const *decl) {
        CXXRecordDecl const *lambda = nullptr;
        Name result{qualifiedName(decl, ctx_, &lambda)};
        if (lambda)
            result.place = place(lambda->getBeginLoc());
        return result;
    }

    // Two places are the same if they have the same code, so also in all instances of a template. Calls in one
    // expression can start at the same place (`f(1)(2)`), but do not end there.
    PlaceId place(SourceRange code) {
        auto const [it, isNew] = places_.try_emplace({code.getBegin(), code.getEnd()}, PlaceId{});
        if (isNew) {
            it->second = PlaceId{static_cast<int>(placeNames_.size())};
            auto const start = ctx_.getSourceManager().getPresumedLoc(code.getBegin());
            std::string const text = start.isValid() ? std::format("{}:{}:{}", std::string_view{start.getFilename()},
                                                                   start.getLine(), start.getColumn())
                                                     : "?";
            // a macro can put several things at one place
            std::string name = text;
            for (int number = 2; !usedPlaceNames_.insert(name).second; ++number)
                name = std::format("{} #{}", text, number);
            placeNames_.push_back(std::move(name));
        }
        return it->second;
    }
    // `<file>:<line>:<column>`, which is another text for every place
    std::string const &placeName(PlaceId id) const { return placeNames_[static_cast<std::size_t>(id)]; }

    // `variable` is an element of `range`, which is how it is known outside of its scope (`groups[...]`)
    void setElementOf(ValueDecl const *variable, Name range) {
        range.text += "[...]";
        elements_.insert_or_assign(id(variable), std::move(range));
    }
    Name const *elementName(VariableId variable) const {
        auto const it = elements_.find(variable);
        return it == elements_.end() ? nullptr : &it->second;
    }

    // The same variable, in a call of its function that is not known: nothing can be filled in for it. `inThisCall` is
    // the opposite, for inside that function.
    VariableId inUnknownCall(VariableId id) {
        auto const *variable = declaration(id);
        auto const [it, isNew] = unknownIds_.try_emplace(variable, VariableId{static_cast<int>(variables_.size())});
        if (isNew)
            variables_.push_back(variable);
        return it->second;
    }
    VariableId inThisCall(VariableId id) const { return ids_.at(declaration(id)); }

    ValueDecl const *declaration(VariableId id) const { return variables_[static_cast<std::size_t>(id)]; }

    // `name` as it should read inside `reader`. A variable of another function gets the name of that function in
    // front, so that it cannot be mistaken for one of the reader's own; one of the reader or of a function around it
    // (for a lambda) is spelled as it is.
    Name visibleFrom(FunctionDecl const *reader, Name const &name) const {
        if (!name.variable)
            return name;
        auto const *variable = declaration(*name.variable);
        auto const *function = owner(variable);
        std::string const scope = function ? functionName(function) + "::" : "";
        bool const own = !function || isWithin(reader, function);
        if (name.length > 0) {
            std::string const spelled = variable->getNameAsString();
            Name result = name.withRoot(Name::of(own ? spelled : scope + spelled, *name.variable));
            result.isReach = name.isReach;
            result.isTimed = name.isTimed;
            return result;
        }
        // the variable cannot be replaced inside the text, so qualify all of it: `f::(end - begin)`
        std::string const open = scope + "(";
        bool const qualified = name.text.starts_with(open) && name.text.ends_with(')');
        Name result = name;
        if (own && qualified)
            result.text = name.text.substr(open.size(), name.text.size() - open.size() - 1);
        else if (!own && !qualified)
            result.text = open + name.text + ")";
        return result;
    }

  private:
    ASTContext const &ctx_;
    PrintingPolicy pp_;
    std::map<ValueDecl const *, VariableId> ids_;
    std::map<ValueDecl const *, VariableId> unknownIds_; // see inUnknownCall
    std::vector<ValueDecl const *> variables_;           // by id
    std::map<VariableId, Name> elements_;
    std::map<std::pair<SourceLocation, SourceLocation>, PlaceId> places_;
    std::vector<std::string> placeNames_; // by id
    std::set<std::string> usedPlaceNames_;

    VariableId id(ValueDecl const *variable) {
        auto const [it, isNew] = ids_.try_emplace(variable, VariableId{static_cast<int>(variables_.size())});
        if (isNew)
            variables_.push_back(variable);
        return it->second;
    }

    // a local variable or parameter in `e` whose name can be read in `text`, which is not one name but a computation
    static ValueDecl const *visibleVariable(Stmt const *e, std::string_view text) {
        if (!e)
            return nullptr;
        if (auto const *ref = dyn_cast<DeclRefExpr>(e))
            if (auto const *decl = ref->getDecl(); isa<VarDecl, BindingDecl>(decl) && owner(decl) &&
                                                   findIdentifier(text, decl->getNameAsString()) != std::string::npos)
                return decl;
        for (auto const *child : e->children())
            if (auto const *found = visibleVariable(child, text))
                return found;
        return nullptr;
    }

    // the name of `fd`, with its class
    std::string functionName(FunctionDecl const *fd) const {
        auto const *method = dyn_cast<CXXMethodDecl>(fd);
        if (!method)
            return fd->getNameAsString();
        if (method->getParent()->isLambda())
            return "lambda@" + std::to_string(ctx_.getSourceManager().getPresumedLineNumber(fd->getLocation()));
        return method->getParent()->getNameAsString() + "::" + fd->getDeclName().getAsString();
    }
};

} // namespace csa
