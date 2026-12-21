// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Clang AST based complexity analysis of the functions in a translation unit.
//
// Model: the cost of a function is a polynomial in symbolic "size" variables.
//  - every operator / statement costs 1
//  - a loop multiplies the cost of its body by a size symbol (e.g. count(values) for a range-for)
//  - a call to a function defined in the translation unit adds the (symbolic) cost of that function
//  - a call to a known standard algorithm / range adaptor is linear (sort: n log n) in its range
//  - other calls are constant
//  - branches are summed (upper bound)
// The input may contain errors: Clang's error recovery still yields an AST that is analyzed as far as possible.
module;

#include "clang/AST/ASTConsumer.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/PrettyPrinter.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/StmtCXX.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendAction.h"
#include "clang/Tooling/CommonOptionsParser.h"
#include "clang/Tooling/Tooling.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/raw_ostream.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

export module csa.analysis;

import csa.polynomial;

using namespace clang;

namespace csa {

export struct Options {
    // also analyze functions defined in files whose path contains this substring (default: only the main file)
    std::string pathFilter;
    // Loops whose bound/range text contains one of these substrings walk a partition, even when that cannot be derived
    // from the code (e.g. the bound is read through an indirection). See the README.
    std::vector<std::string> partitioned;
    // Facts about the input that the code does not show, applied in order to every result: each monomial `pattern`
    // (e.g. `total(row_indptr_[...])`, or a product) is replaced by `bound` wherever it divides a term. See the README.
    std::vector<std::pair<Monomial, Poly>> bounds;
};

export struct Result {
    std::string name;
    std::string file;
    unsigned line;
    Poly cost;
    bool recursive = false;
};

namespace {
// ---- analysis --------------------------------------------------------------------------------------------------

// standard algorithms / range adaptors that are linear in (the size of) their range argument
const std::set<std::string> linearCalls = {
    "transform",   "accumulate",  "reduce", "for_each",      "copy",        "copy_if",   "fill",
    "find",        "find_if",     "count",  "count_if",      "any_of",      "all_of",    "none_of",
    "equal",       "to",          "filter", "reverse",       "remove",      "remove_if", "replace",
    "min_element", "max_element", "iota",   "inner_product", "partial_sum",
};
const std::set<std::string> nlognCalls = {"sort", "stable_sort", "partial_sort", "nth_element"};

// all overriders (with a body) of every virtual method in the translation unit, found through every base they override
class OverriderCollector : public RecursiveASTVisitor<OverriderCollector> {
  public:
    std::map<CXXMethodDecl const *, std::vector<CXXMethodDecl const *>> overriders;

    bool shouldVisitTemplateInstantiations() const { return true; }

    bool VisitCXXMethodDecl(CXXMethodDecl *method) {
        if (!method->isThisDeclarationADefinition() || !method->isVirtual())
            return true;
        std::set<CXXMethodDecl const *> seen;
        auto addBases = [&](this auto &&self, CXXMethodDecl const *m) -> void {
            for (auto const *base : m->overridden_methods())
                if (seen.insert(base->getCanonicalDecl()).second) {
                    overriders[base->getCanonicalDecl()].push_back(method);
                    self(base);
                }
        };
        addBases(method);
        return true;
    }
};

class Analyzer {
  public:
    Analyzer(ASTContext &ctx, Options const &opts) : ctx_(ctx), opts_(opts), pp_(ctx.getPrintingPolicy()) {
        pp_.SuppressScope = false;
        OverriderCollector collector;
        collector.TraverseDecl(ctx.getTranslationUnitDecl());
        overriders_ = std::move(collector.overriders);
    }

    Poly functionCost(FunctionDecl const *fd, bool &recursive) {
        fd = fd->getCanonicalDecl();
        if (auto it = memo_.find(fd); it != memo_.end())
            return it->second;
        if (inProgress_.contains(fd)) {
            recursive = true;
            return Poly::symbol("depth(" + fd->getNameAsString() + ")");
        }
        inProgress_.insert(fd);
        Poly p = Poly::constant(1);
        if (auto const *body = definitionBody(fd))
            p += cost(body, recursive);
        inProgress_.erase(fd);
        return memo_[fd] = p;
    }

  private:
    ASTContext &ctx_;
    Options const &opts_;
    PrintingPolicy pp_;
    std::map<FunctionDecl const *, Poly> memo_;
    std::set<FunctionDecl const *> inProgress_;
    std::map<CXXMethodDecl const *, std::vector<CXXMethodDecl const *>> overriders_;
    std::string pipeLhs_; // range on the left of the operator| currently being evaluated

    // The enclosing loops: their loop variable and, for a range-for, the text of the range. A loop whose bound depends
    // on an enclosing loop variable walks a partition of some sequence (e.g. the rows of a sparse matrix): over all
    // iterations of the enclosing loop it visits each element once, which is linear in the total, not a product.
    struct EnclosingLoop {
        ValueDecl const *variable;
        std::string rangeText;                  // empty for an index loop
        ValueDecl const *partitionOf = nullptr; // set if this loop itself walks a partition of that enclosing loop
    };
    std::vector<EnclosingLoop> enclosing_;

    static bool isTotal(Monomial const &m) {
        return std::ranges::any_of(m, [](auto const &sym) { return sym.first.starts_with("total("); });
    }

    // n * body, except that totals over partitions inside the body already cover all iterations of this loop
    static Poly scaleLoop(Poly const &n, Poly const &body) {
        Poly scaled, kept;
        for (auto const &[m, c] : body.terms) {
            Poly term;
            term.terms[m] = c;
            (isTotal(m) ? kept : scaled) += term;
        }
        return n * scaled + kept;
    }

    // the innermost enclosing loop whose variable occurs in `e`, if any. A structured binding (`auto [a, b] : range`)
    // refers to its loop variable too; `via` then receives that binding.
    int dependsOnEnclosing(Stmt const *e, ValueDecl const **via = nullptr) const {
        for (int i = static_cast<int>(enclosing_.size()) - 1; i >= 0; --i)
            if (references(e, enclosing_[i].variable, via))
                return i;
        return -1;
    }

    static bool references(Stmt const *e, ValueDecl const *variable, ValueDecl const **via) {
        if (!e || !variable)
            return false;
        if (auto const *ref = dyn_cast<DeclRefExpr>(e)) {
            if (ref->getDecl() == variable)
                return true;
            if (auto const *binding = dyn_cast<BindingDecl>(ref->getDecl());
                binding && binding->getDecomposedDecl() == variable) {
                if (via)
                    *via = binding;
                return true;
            }
        }
        return std::ranges::any_of(e->children(), [&](Stmt const *child) { return references(child, variable, via); });
    }

    struct LoopSize {
        std::string symbol;
        ValueDecl const *partitionOf = nullptr;
    };

    // The size symbol of a loop over `what` (a bound or range):
    //  - total(X): the loop walks a partition of an enclosing loop; summed over that loop, every element is visited
    //  once
    //  - max(X):   the loop walks the same partition as an enclosing partitioned loop (e.g. a row of a sparse matrix
    //              within a row): per outer iteration it visits one whole part, so over all parts: total(X) * max(X)
    //  - count(X) / X: a size of its own
    LoopSize loopSize(Stmt const *what, std::string const &plain, bool isRange) {
        std::string const own = isRange ? "count(" + plain + ")" : plain;
        ValueDecl const *via = nullptr;
        int outer = dependsOnEnclosing(what, &via);
        if (outer >= 0) {
            auto const &loop = enclosing_[outer];
            // named after the structured binding if there is one (`load_gens` in `auto [bus, load_gens]`)
            // A loop directly over the enclosing loop variable (`for (x : group)`) is named after the enclosing range;
            // a loop over something derived from it (`indptr[g + 1]`, `regulators.get_element_range(i)`) walks a
            // partition of that container, which names it.
            auto const *whatExpr = dyn_cast<Expr>(what);
            auto const *direct = whatExpr ? dyn_cast<DeclRefExpr>(whatExpr->IgnoreParenImpCasts()) : nullptr;
            std::string const base = via                                 ? via->getNameAsString()
                                     : direct && !loop.rangeText.empty() ? loop.rangeText
                                                                         : plain;
            for (std::size_t i = outer + 1; i < enclosing_.size(); ++i)
                if (enclosing_[i].partitionOf == loop.variable)
                    return {"max(" + base + ")", nullptr};
            return {"total(" + base + ")", loop.variable};
        }
        for (auto const &hint : opts_.partitioned)
            if (plain.contains(hint))
                return {"total(" + plain + ")", nullptr};
        return {own, nullptr};
    }

    static Stmt const *definitionBody(FunctionDecl const *fd) {
        FunctionDecl const *def = nullptr;
        if (fd->hasBody(def))
            return def->getBody();
        if (auto const *pattern = fd->getTemplateInstantiationPattern(); pattern && pattern->hasBody(def))
            return def->getBody();
        return nullptr;
    }

    static bool isIdentifierChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

    // the position just past the bracket that closes the one at `open` (`<>`, `()`, `[]` or `{}`), or npos
    static std::size_t closing(std::string_view text, std::size_t open) {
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
    static std::string shortTypeName(std::string_view type) {
        std::string bare;
        for (std::size_t i = 0; i < type.size(); ++i) {
            if (type[i] == '<') {
                std::size_t end = closing(type, i);
                if (end == std::string_view::npos)
                    break;
                i = end - 1;
            } else {
                bare += type[i];
            }
        }
        if (auto scope = bare.rfind("::"); scope != std::string::npos)
            bare.erase(0, scope + 2);
        std::erase_if(bare, [](char c) { return c == '*' || c == '&'; });
        for (std::string_view cv : {"const ", "volatile ", " const", " volatile"})
            for (std::size_t pos; (pos = bare.find(cv)) != std::string::npos;)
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
        if (auto it = graphIterators.find(bare); it != graphIterators.end())
            return it->second;
        return bare;
    }

    // Casts and template arguments are noise in a size symbol: `static_cast<T>(e)` is `e`, and a CRTP downcast of
    // `this` (`*static_cast<Derived const *>(this)`) is named after the type. A template-id (`name<args>`) loses its
    // arguments, and library namespaces (`boost::`, `detail::`, `iterators::`) their qualification.
    static std::string simplifyTypes(std::string text) {
        for (std::string_view cast : {"static_cast<", "const_cast<", "reinterpret_cast<", "dynamic_cast<"}) {
            for (std::size_t pos; (pos = text.find(cast)) != std::string::npos;) {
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
                } else if (from > 0 && text[from - 1] == '*' && arg.starts_with("&")) {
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
        for (std::string_view scope : {"boost::", "iterators::", "detail::", "graph_detail::"})
            for (std::size_t pos = 0; (pos = text.find(scope, pos)) != std::string::npos;) {
                if (pos > 0 && isIdentifierChar(text[pos - 1])) {
                    ++pos;
                    continue;
                }
                text.erase(pos, scope.size());
            }
        return text;
    }

    // A readable symbol name: `std::` and `this->` noise removed, `v.size()` / `v.begin()` spelled as the range `v`,
    // casts and template arguments dropped (see simplifyTypes), and the contents of brackets/parentheses/braces
    // collapsed (`indptr[i + 1]` -> `indptr[...]`).
    static std::string normalizeSymbol(std::string text) {
        auto replaceAll = [&](std::string_view from, std::string_view to) {
            for (std::size_t pos = 0; (pos = text.find(from, pos)) != std::string::npos; pos += to.size())
                text.replace(pos, from.size(), to);
        };
        replaceAll("std::", "");
        replaceAll("this->", "");
        text = simplifyTypes(std::move(text));
        for (std::string_view suffix : {".begin()", ".end()", ".cbegin()", ".cend()"})
            if (text.size() > suffix.size() && text.ends_with(suffix))
                text.resize(text.size() - suffix.size());
        for (std::string_view suffix : {".size()", ".length()"})
            if (text.size() > suffix.size() && text.ends_with(suffix))
                return "count(" + normalizeSymbol(text.substr(0, text.size() - suffix.size())) + ")";
        for (std::string_view prefix : {"size(", "ssize("})
            if (text.starts_with(prefix) && text.ends_with(")"))
                return "count(" + normalizeSymbol(text.substr(prefix.size(), text.size() - prefix.size() - 1)) + ")";

        std::string out;
        int depth = 0;
        for (char c : text) {
            if (c == '(' || c == '[' || c == '{') {
                if (depth++ == 0) {
                    out += c;
                    out += "...";
                }
            } else if (c == ')' || c == ']' || c == '}') {
                if (--depth == 0)
                    out += c;
            } else if (depth == 0) {
                out += c;
            }
        }
        return out;
    }

    std::string print(Stmt const *s) {
        std::string out;
        llvm::raw_string_ostream os(out);
        if (s)
            s->printPretty(os, nullptr, pp_);
        return normalizeSymbol(std::move(out));
    }

    // The cap of a while/do loop that counts its iterations: a comparison between a counter that is incremented in the
    // loop (`num_iter++ == max_iter`, `i < n` with `++i`) and an expression that is not (`max_iter`, `n`).
    Expr const *iterationCap(Stmt const *cond, Stmt const *body) const {
        std::set<ValueDecl const *> counters;
        auto collect = [&](this auto &&self, Stmt const *st) -> void {
            if (!st)
                return;
            if (auto const *u = dyn_cast<UnaryOperator>(st); u && u->isIncrementOp())
                if (auto const *ref = dyn_cast<DeclRefExpr>(u->getSubExpr()->IgnoreParenImpCasts()))
                    counters.insert(ref->getDecl());
            if (auto const *c = dyn_cast<CompoundAssignOperator>(st); c && c->getOpcode() == BO_AddAssign)
                if (auto const *ref = dyn_cast<DeclRefExpr>(c->getLHS()->IgnoreParenImpCasts()))
                    counters.insert(ref->getDecl());
            for (auto const *child : st->children())
                self(child);
        };
        collect(cond);
        collect(body);
        auto mentionsCounter = [&](Stmt const *st) {
            return std::ranges::any_of(counters, [&](ValueDecl const *v) { return references(st, v, nullptr); });
        };
        // A literal 0 (`num_iter == 0`: "run at least once") and a floating-point bound (a tolerance) are not counts.
        auto isCount = [&](Expr const *e) {
            e = e->IgnoreParenImpCasts();
            if (auto const *literal = dyn_cast<IntegerLiteral>(e); literal && literal->getValue() == 0)
                return false;
            return !e->getType()->isFloatingType();
        };
        auto exits = [](this auto &&self, Stmt const *st) -> bool {
            if (!st)
                return false;
            if (isa<BreakStmt, ReturnStmt, CXXThrowExpr>(st))
                return true;
            return std::ranges::any_of(st->children(), [&](Stmt const *child) { return self(child); });
        };
        // a comparison guarding a break/return/throw is the cap; otherwise the first one in the condition or body
        Expr const *guard = nullptr;
        Expr const *first = nullptr;
        auto search = [&](this auto &&self, Stmt const *st, bool guarding) -> void {
            if (!st)
                return;
            if (auto const *b = dyn_cast<BinaryOperator>(st); b && b->isComparisonOp()) {
                bool lhs = mentionsCounter(b->getLHS());
                bool rhs = mentionsCounter(b->getRHS());
                Expr const *other = lhs ? b->getRHS() : b->getLHS();
                if (lhs != rhs && isCount(other)) {
                    if (guarding && !guard)
                        guard = other;
                    if (!first)
                        first = other;
                }
            }
            if (auto const *branch = dyn_cast<IfStmt>(st)) {
                self(branch->getCond(), exits(branch->getThen()));
                self(branch->getThen(), false);
                self(branch->getElse(), false);
                return;
            }
            for (auto const *child : st->children())
                self(child, guarding);
        };
        if (!counters.empty()) {
            search(cond, false);
            search(body, false);
        }
        return guard ? guard : first;
    }

    // the iteration count symbol of a while/do loop: its cap if it has one, else a placeholder named after the line
    Poly whileIterations(Stmt const *loop, Stmt const *cond, Stmt const *body) {
        if (Expr const *cap = iterationCap(cond, body)) {
            cap = cap->IgnoreParenImpCasts();
            if (!cap->isValueDependent())
                if (auto v = cap->getIntegerConstantExpr(ctx_))
                    return Poly::constant(std::max<long>(v->getSExtValue(), 1));
            return Poly::symbol(print(cap));
        }
        return Poly::symbol(loopSymbol(loop, "iter"));
    }

    static bool isCompileTimeConstant(Expr const *e) {
        auto const *ref = dyn_cast<DeclRefExpr>(e->IgnoreParenImpCasts());
        if (!ref)
            return false;
        if (isa<NonTypeTemplateParmDecl>(ref->getDecl()))
            return true;
        auto const *var = dyn_cast<VarDecl>(ref->getDecl());
        return var && var->isConstexpr();
    }

    std::string loopSymbol(Stmt const *s, char const *what) {
        return std::string(what) + "@" +
               std::to_string(ctx_.getSourceManager().getPresumedLineNumber(s->getBeginLoc()));
    }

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

    static bool arityFits(FunctionDecl const *fd, std::size_t nargs) {
        return nargs <= fd->getNumParams() && nargs >= fd->getMinRequiredArguments();
    }

    // the candidate with a body that accepts `nargs` arguments, if there is exactly one: without overload resolution
    // an ambiguous pick could be a different function (and even look like recursion)
    static FunctionDecl const *pickOverload(auto const &candidates, std::size_t nargs) {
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

    static CXXRecordDecl const *recordOf(QualType type) {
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
    static FunctionDecl const *resolveCallee(Expr const *call) {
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

    // express the cost of `callee` in terms of the arguments of this call
    Poly substituteArguments(Poly const &calleeCost, FunctionDecl const *callee, CallExpr const *call) {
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
            // Passing an element of a partition (a structured binding or the variable of a range-for) to a function
            // that loops over it: summed over the enclosing loop that is the total, not a product.
            ValueDecl const *via = nullptr;
            if (int outer = dependsOnEnclosing(arg, &via);
                outer >= 0 && (via || !enclosing_[outer].rangeText.empty())) {
                std::string base = via                     ? via->getNameAsString()
                                   : isa<DeclRefExpr>(arg) ? enclosing_[outer].rangeText
                                                           : print(arg);
                if (base.starts_with("count(") && base.ends_with(")"))
                    base = base.substr(6, base.size() - 7);
                mapping[param] = mapping["count(" + param + ")"] = Poly::symbol("total(" + base + ")");
                continue;
            }
            if (arg->isValueDependent() || !arg->getIntegerConstantExpr(ctx_)) {
                std::string text = print(arg);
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
    std::string rangeName(Expr const *e) {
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
        return print(e);
    }

    // A resolved call to a function outside namespace std (and its nested namespaces) that merely shares the name of a
    // standard algorithm, e.g. Boost's `iterator_core_access::equal`: not a linear algorithm. Unresolved calls (in
    // code with errors or in templates) still go by name.
    static bool isNonStandard(Expr const *call) {
        FunctionDecl const *fd = resolveCallee(call);
        if (!fd)
            return false;
        for (DeclContext const *dc = fd->getDeclContext(); dc; dc = dc->getParent())
            if (dc->isStdNamespace())
                return false;
        return true;
    }

    Poly callCost(Expr const *call, bool &rec) {
        std::string name = calleeName(call);
        auto args = [&](Expr const *c) {
            std::vector<Expr const *> v;
            if (auto const *ce = dyn_cast<CallExpr>(c))
                for (auto const *a : ce->arguments())
                    v.push_back(a);
            return v;
        };
        Poly argCost;
        for (auto const *a : args(call))
            argCost += cost(a, rec);

        // piping: `range | adaptor(...)`: the adaptor works on the range on the left
        if (auto const *op = dyn_cast<CXXOperatorCallExpr>(call); op && op->getOperator() == OO_Pipe) {
            // evaluate rhs with knowledge of the lhs
            auto saved = pipeLhs_;
            Poly c = Poly::constant(1);
            c += cost(op->getArg(0), rec);
            pipeLhs_ = print(op->getArg(0));
            c += cost(op->getArg(1), rec);
            pipeLhs_ = saved;
            return c;
        }

        bool nlogn = nlognCalls.contains(name);
        if ((linearCalls.contains(name) || nlogn) && !isNonStandard(call)) {
            std::string range = pipeLhs_;
            for (auto const *a : args(call)) {
                if (!range.empty())
                    break;
                if (!isa<LambdaExpr>(a->IgnoreParenImpCasts()))
                    range = rangeName(a);
            }
            if (range.empty())
                range = "range";
            Poly n = Poly::symbol("count(" + range + ")");
            Poly perElement = Poly::constant(1);
            for (auto const *a : args(call))
                if (auto const *l = dyn_cast<LambdaExpr>(a->IgnoreParenImpCasts()))
                    perElement += cost(l->getBody(), rec);
            Poly c = n * perElement;
            if (nlogn)
                c = c * Poly::symbol("log(count(" + range + "))");
            pipeLhs_.clear();
            return c + argCost;
        }

        Poly c = Poly::constant(1) + argCost;
        FunctionDecl const *fd = resolveCallee(call);
        if (fd && !ctx_.getSourceManager().isInSystemHeader(fd->getLocation())) {
            c += substituteArguments(functionCost(fd, rec), fd, cast<CallExpr>(call));
            // a virtual call may reach any overrider: add them all (an upper bound; usually there is one)
            if (auto const *method = dyn_cast<CXXMethodDecl>(fd); method && method->isVirtual())
                if (auto it = overriders_.find(method->getCanonicalDecl()); it != overriders_.end())
                    for (auto const *overrider : it->second)
                        c += substituteArguments(functionCost(overrider, rec), overrider, cast<CallExpr>(call));
        }
        return c;
    }

    Poly cost(Stmt const *s, bool &rec) {
        if (!s)
            return {};

        switch (s->getStmtClass()) {
        case Stmt::ForStmtClass: {
            auto const *f = cast<ForStmt>(s);
            ValueDecl const *variable = nullptr;
            if (auto const *decls = dyn_cast_or_null<DeclStmt>(f->getInit()); decls && decls->isSingleDecl())
                variable = dyn_cast<VarDecl>(decls->getSingleDecl());
            LoopSize size{loopSymbol(s, "iter")};
            long constantBound = 0;
            if (auto const *cond = dyn_cast_or_null<BinaryOperator>(f->getCond())) {
                Expr const *bound = cond->getRHS()->IgnoreParenImpCasts();
                if (!bound->isValueDependent())
                    if (auto v = bound->getIntegerConstantExpr(ctx_))
                        constantBound = std::max<long>(v->getSExtValue(), 1);
                // a compile-time constant that cannot be evaluated yet (template parameter, constexpr member of a
                // template) does not scale with the input
                if (!constantBound && isCompileTimeConstant(bound))
                    constantBound = 1;
                if (!constantBound)
                    size = loopSize(bound, print(bound), false);
            }
            enclosing_.push_back({variable, {}, size.partitionOf});
            Poly body = Poly::constant(1) + cost(f->getCond(), rec) + cost(f->getInc(), rec) + cost(f->getBody(), rec);
            enclosing_.pop_back();
            Poly n = constantBound ? Poly::constant(constantBound) : Poly::symbol(size.symbol);
            return cost(f->getInit(), rec) + scaleLoop(n, body);
        }
        case Stmt::CXXForRangeStmtClass: {
            auto const *f = cast<CXXForRangeStmt>(s);
            std::string range = print(f->getRangeInit());
            LoopSize size = loopSize(f->getRangeInit(), range, true);
            enclosing_.push_back({f->getLoopVariable(), range, size.partitionOf});
            Poly body = Poly::constant(1) + cost(f->getBody(), rec);
            enclosing_.pop_back();
            return cost(f->getRangeInit(), rec) + scaleLoop(Poly::symbol(size.symbol), body);
        }
        case Stmt::WhileStmtClass: {
            auto const *w = cast<WhileStmt>(s);
            return scaleLoop(whileIterations(s, w->getCond(), w->getBody()),
                             Poly::constant(1) + cost(w->getCond(), rec) + cost(w->getBody(), rec));
        }
        case Stmt::DoStmtClass: {
            auto const *w = cast<DoStmt>(s);
            return scaleLoop(whileIterations(s, w->getCond(), w->getBody()),
                             Poly::constant(1) + cost(w->getCond(), rec) + cost(w->getBody(), rec));
        }
        case Stmt::LambdaExprClass: // body is accounted for where it is called
            return {};
        case Stmt::CallExprClass:
        case Stmt::CXXMemberCallExprClass:
        case Stmt::CXXOperatorCallExprClass:
        case Stmt::RecoveryExprClass:
            if (auto const *e = dyn_cast<Expr>(s); e && (isa<CallExpr>(e) || !calleeName(e).empty()))
                return callCost(e, rec);
            break;
        case Stmt::BinaryOperatorClass:
        case Stmt::CompoundAssignOperatorClass:
        case Stmt::UnaryOperatorClass:
        case Stmt::ArraySubscriptExprClass:
        case Stmt::ConditionalOperatorClass:
        case Stmt::ReturnStmtClass:
            return Poly::constant(1) + children(s, rec);
        default:
            break;
        }
        return children(s, rec);
    }

    Poly children(Stmt const *s, bool &rec) {
        Poly p;
        for (auto const *c : s->children())
            p += cost(c, rec);
        return p;
    }
};

class Visitor : public RecursiveASTVisitor<Visitor> {
  public:
    Visitor(ASTContext &ctx, Analyzer &an, Options const &opts, std::vector<Result> &results)
        : ctx_(ctx), an_(an), opts_(opts), results_(results) {}
    bool shouldVisitTemplateInstantiations() const { return true; }

    bool VisitFunctionDecl(FunctionDecl *fd) {
        auto &sm = ctx_.getSourceManager();
        if (!fd->isThisDeclarationADefinition() || fd->isImplicit())
            return true;
        bool wanted = sm.isInMainFile(fd->getLocation()) ||
                      (!opts_.pathFilter.empty() &&
                       sm.getFilename(sm.getSpellingLoc(fd->getLocation())).contains(opts_.pathFilter));
        if (!wanted)
            return true;
        // a template pattern with instantiations is reported through its instantiations
        if (auto const *ft = fd->getDescribedFunctionTemplate(); ft && !ft->specializations().empty())
            return true;
        Result r;
        r.name = fd->getQualifiedNameAsString();
        if (auto const *args = fd->getTemplateSpecializationArgs()) {
            r.name += "<";
            llvm::raw_string_ostream os(r.name);
            for (unsigned i = 0; i < args->size(); ++i) {
                if (i)
                    os << ", ";
                args->get(i).print(ctx_.getPrintingPolicy(), os, true);
            }
            os << ">";
        }
        r.file = sm.getFilename(fd->getLocation()).str();
        r.line = sm.getPresumedLineNumber(fd->getLocation());
        r.cost = an_.functionCost(fd, r.recursive);
        for (auto const &[pattern, bound] : opts_.bounds)
            r.cost = r.cost.rewrite(pattern, bound);
        results_.push_back(std::move(r));
        return true;
    }

  private:
    ASTContext &ctx_;
    Analyzer &an_;
    Options const &opts_;
    std::vector<Result> &results_;
};

class Consumer : public ASTConsumer {
  public:
    Consumer(Options const &opts, std::vector<Result> &results) : opts_(opts), results_(results) {}
    void HandleTranslationUnit(ASTContext &ctx) override {
        Analyzer an(ctx, opts_);
        Visitor(ctx, an, opts_, results_).TraverseDecl(ctx.getTranslationUnitDecl());
    }

  private:
    Options const &opts_;
    std::vector<Result> &results_;
};

class Action : public ASTFrontendAction {
  public:
    Action(Options const &opts, std::vector<Result> &results) : opts_(opts), results_(results) {}
    std::unique_ptr<ASTConsumer> CreateASTConsumer(CompilerInstance &, StringRef) override {
        return std::make_unique<Consumer>(opts_, results_);
    }

  private:
    Options const &opts_;
    std::vector<Result> &results_;
};

class Factory : public tooling::FrontendActionFactory {
  public:
    Factory(Options const &opts, std::vector<Result> &results) : opts_(opts), results_(results) {}
    std::unique_ptr<FrontendAction> create() override { return std::make_unique<Action>(opts_, results_); }

  private:
    Options const &opts_;
    std::vector<Result> &results_;
};

} // namespace

// Analyze the given source files (compiled with the flags from the compilation database). The input need not compile:
// the returned results cover whatever Clang's error recovery leaves of it.
export std::vector<Result> analyze(tooling::CompilationDatabase const &compilations,
                                   std::vector<std::string> const &sourcePaths, Options const &options,
                                   bool hideDiagnostics = false) {
    tooling::ClangTool tool(compilations, sourcePaths);
    tool.appendArgumentsAdjuster(tooling::getInsertArgumentAdjuster(
        {"-fsyntax-only", "-resource-dir", CSA_CLANG_RESOURCE_DIR, "-ferror-limit=0"},
        tooling::ArgumentInsertPosition::END));
    IgnoringDiagConsumer ignore;
    if (hideDiagnostics)
        tool.setDiagnosticConsumer(&ignore);

    std::vector<Result> results;
    Factory factory(options, results);
    tool.run(&factory); // return code ignored: input may not compile yet
    std::ranges::sort(
        results, [](Result const &a, Result const &b) { return std::tie(a.file, a.line) < std::tie(b.file, b.line); });
    return results;
}

} // namespace csa
