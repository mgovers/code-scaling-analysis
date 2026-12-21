// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// How sizes are named: source expressions printed and shortened to readable symbols.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/PrettyPrinter.h"
#include "clang/AST/Stmt.h"
#include "llvm/Support/raw_ostream.h"

#include <cctype>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>

export module csa.symbols;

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
std::string simplifyTypes(std::string text) {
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

} // namespace

// A readable symbol name: `std::` and `this->` noise removed, `v.size()` / `v.begin()` spelled as the range `v`,
// casts and template arguments dropped (see simplifyTypes), and the contents of brackets/parentheses/braces
// collapsed (`indptr[i + 1]` -> `indptr[...]`).
export std::string normalizeSymbol(std::string text) {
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

// Prints source expressions as symbol names (see normalizeSymbol).
export class SymbolPrinter {
  public:
    explicit SymbolPrinter(ASTContext const &ctx) : pp_(ctx.getPrintingPolicy()) { pp_.SuppressScope = false; }

    std::string print(Stmt const *s) const {
        std::string out;
        llvm::raw_string_ostream os(out);
        if (s)
            s->printPretty(os, nullptr, pp_);
        return normalizeSymbol(std::move(out));
    }

  private:
    PrintingPolicy pp_;
};

} // namespace csa
