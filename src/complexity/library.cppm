// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What is known about functions whose code is not analyzed: which ones are constant, and which ones find an element of
// an associative container. This is a list of what is known, with a rule for each group. Whatever it does not mention
// is not constant, as far as the analysis can tell.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Type.h"
#include "clang/Basic/Builtins.h"
#include "clang/Basic/SourceManager.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <vector>

export module csa.library;

using namespace clang;

namespace csa {

// whether `decl` is in namespace std or a namespace or class inside it, or in what libstdc++ adds to that
export bool isInStd(Decl const *decl) {
    for (auto const *dc = decl->getDeclContext(); dc; dc = dc->getParent())
        if (auto const *space = dyn_cast<NamespaceDecl>(dc);
            dc->isStdNamespace() || (space && space->getDeclName().getAsString() == "__gnu_cxx"))
            return true;
    return false;
}

namespace {

using Names = std::set<std::string_view>;

// ---- classes ----

// Containers that know their size and keep their elements themselves. Views that compute their elements are not here:
// the `begin()` of a filter searches for the first element.
Names const containers{"vector",
                       "deque",
                       "array",
                       "basic_string",
                       "basic_string_view",
                       "span",
                       "list",
                       "forward_list",
                       "map",
                       "multimap",
                       "set",
                       "multiset",
                       "unordered_map",
                       "unordered_multimap",
                       "unordered_set",
                       "unordered_multiset",
                       "initializer_list",
                       "bitset"};
// containers that find their elements by key: by comparing in a balanced tree, or in a table by a hash
Names const trees{"map", "multimap", "set", "multiset"};
Names const hashTables{"unordered_map", "unordered_multimap", "unordered_set", "unordered_multiset"};
// one block of memory: elements are found by index, and freeing it takes one step if the elements need none
Names const contiguous{"vector", "array", "basic_string", "basic_string_view", "span", "initializer_list", "bitset"};
Names const views{"basic_string_view", "span"};
// these can add an element at the end, and use one of those
Names const growing{"vector", "basic_string", "deque", "list"};
Names const adaptors{"stack", "queue"};

// Views that compute each element in one step, if what they are a view of does. A `single_view` holds its element.
Names const plainViews{"iota_view",     "subrange",  "ref_view",    "zip_view",    "enumerate_view",
                       "elements_view", "take_view", "single_view", "common_view", "reverse_view"};
// the function objects in `std::views` that make those
Names const viewMakers{"iota", "zip",    "enumerate", "take",   "all",    "single",
                       "keys", "values", "elements",  "common", "reverse"};

// Iterators of those containers, in libstdc++ and libc++. Going from one node of a tree to the next is amortized.
Names const randomAccessIterators{"__normal_iterator", "_Deque_iterator", "_Bit_iterator",   "_Bit_const_iterator",
                                  "__wrap_iter",       "__bounded_iter",  "__deque_iterator"};
Names const nodeIterators{"_List_iterator",           "_List_const_iterator",      "_Fwd_list_iterator",
                          "_Fwd_list_const_iterator", "_Rb_tree_iterator",         "_Rb_tree_const_iterator",
                          "_Node_iterator",           "_Node_const_iterator",      "_Node_iterator_base",
                          "__list_iterator",          "__list_const_iterator",     "__forward_list_iterator",
                          "__tree_iterator",          "__tree_const_iterator",     "__map_iterator",
                          "__map_const_iterator",     "__hash_iterator",           "__hash_const_iterator",
                          "__hash_map_iterator",      "__hash_map_const_iterator", "__forward_list_const_iterator"};
// these do what the iterator that they are given does
Names const iteratorAdapters{"reverse_iterator", "move_iterator"};

// A fixed number of values of their template arguments, and nothing else: every operation on them is constant if it is
// for the arguments.
Names const values{"pair",
                   "tuple",
                   "optional",
                   "variant",
                   "complex",
                   "duration",
                   "time_point",
                   "ratio",
                   "steady_clock",
                   "system_clock",
                   "monostate",
                   "nullopt_t",
                   "in_place_t",
                   "strong_ordering",
                   "weak_ordering",
                   "partial_ordering",
                   "integral_constant",
                   "_Bit_reference",
                   "high_resolution_clock",
                   "__unspec"}; // the 0 in `(a <=> b) < 0`
// these hold something, which their observers do not touch
Names const holders{"optional",
                    "variant",
                    "expected",
                    "unique_ptr",
                    "shared_ptr",
                    "weak_ptr",
                    "__shared_ptr",
                    "__shared_ptr_access",
                    "__weak_ptr",
                    "reference_wrapper",
                    "_Optional_base_impl",
                    "exception_ptr"};
Names const pointers{"unique_ptr", "shared_ptr", "__shared_ptr", "weak_ptr", "__weak_ptr"};
Names const atomics{"atomic", "__atomic_base", "__atomic_float", "atomic_flag", "atomic_ref"};
Names const mutexes{"mutex",       "recursive_mutex",       "shared_mutex",
                    "timed_mutex", "recursive_timed_mutex", "shared_timed_mutex",
                    "__mutex_base"};
Names const locks{"lock_guard", "unique_lock", "shared_lock"}; // of one of those
Names const exceptions{"exception",    "logic_error",   "invalid_argument",    "domain_error",      "length_error",
                       "out_of_range", "runtime_error", "range_error",         "overflow_error",    "underflow_error",
                       "bad_alloc",    "bad_cast",      "bad_optional_access", "bad_variant_access"};
// operators as objects; they are constant if the operator is
Names const operatorObjects{"less",         "less_equal",        "greater", "greater_equal", "equal_to",
                            "not_equal_to", "compare_three_way", "plus",    "minus",         "multiplies",
                            "divides",      "modulus",           "negate",  "logical_and",   "logical_or",
                            "logical_not",  "bit_and",           "bit_or",  "bit_xor",       "bit_not"};

// ---- member functions ----

Names const containerObservers{
    "size", "length",        "empty",        "max_size",      "capacity",   "begin",       "end",   "cbegin",
    "cend", "rbegin",        "rend",         "crbegin",       "crend",      "data",        "c_str", "front",
    "back", "get_allocator", "before_begin", "cbefore_begin", "size_bytes", "bucket_count"};
Names const holderObservers{"get",       "has_value", "value",   "error",     "index",     "valueless_by_exception",
                            "use_count", "expired",   "release", "operator*", "operator->"};
Names const atomicOperations{"load",
                             "store",
                             "exchange",
                             "compare_exchange_weak",
                             "compare_exchange_strong",
                             "fetch_add",
                             "fetch_sub",
                             "fetch_and",
                             "fetch_or",
                             "fetch_xor",
                             "test",
                             "test_and_set",
                             "clear",
                             "is_lock_free"};
Names const valueMembers{"count", "real",  "imag",     "zero",  "min",     "max", "now", "time_since_epoch",
                         "swap",  "value", "value_or", "reset", "emplace", "flip"};
// constant on average over many calls, if adding or removing one element is
Names const amortized{"push_back", "pop_back", "push_front", "pop_front"};
Names const adaptorMembers{"push", "pop", "top", "front", "back", "empty", "size"};

// ---- free functions and function objects ----

// these only pass on or refer to what they are given
Names const casts{"move",
                  "forward",
                  "forward_like",
                  "move_if_noexcept",
                  "addressof",
                  "as_const",
                  "launder",
                  "to_address",
                  "to_underlying",
                  "bit_cast",
                  "get",
                  "get_if",
                  "holds_alternative",
                  "tie",
                  "forward_as_tuple",
                  "ref",
                  "cref",
                  "unreachable",
                  "is_constant_evaluated",
                  "back_inserter",
                  "__addressof",
                  "__to_address"};
Names const accessors{"begin", "end",  "cbegin", "cend", "rbegin", "rend", "crbegin",
                      "crend", "data", "cdata",  "size", "ssize",  "empty"};
Names const iteratorSteps{"next", "prev", "advance", "distance"};
Names const arithmetic{
    // on numbers
    "abs", "fabs", "fmod", "remainder", "remquo", "fma", "fmax", "fmin", "fdim", "exp", "exp2", "expm1", "log", "log10",
    "log2", "log1p", "pow", "sqrt", "cbrt", "hypot", "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sinh",
    "cosh", "tanh", "asinh", "acosh", "atanh", "erf", "erfc", "tgamma", "lgamma", "ceil", "floor", "trunc", "round",
    "lround", "llround", "nearbyint", "rint", "lrint", "llrint", "frexp", "ldexp", "modf", "scalbn", "scalbln", "ilogb",
    "logb", "nextafter", "nexttoward", "copysign", "fpclassify", "isfinite", "isinf", "isnan", "isnormal", "signbit",
    "isgreater", "isgreaterequal", "isless", "islessequal", "islessgreater", "isunordered", "lerp", "midpoint", "div",
    // on complex numbers
    "real", "imag", "arg", "norm", "conj", "proj", "polar",
    // on bits
    "popcount", "countl_zero", "countl_one", "countr_zero", "countr_one", "bit_ceil", "bit_floor", "bit_width",
    "has_single_bit", "rotl", "rotr", "byteswap",
    // on a fixed number of values
    "min", "max", "minmax", "clamp", "swap", "exchange", "make_pair", "make_tuple", "make_optional", "cmp_equal",
    "cmp_not_equal", "cmp_less", "cmp_greater", "cmp_less_equal", "cmp_greater_equal", "in_range", "duration_cast",
    "time_point_cast", "is_eq", "is_neq", "is_lt", "is_lteq", "is_gt", "is_gteq"};
// Of C, besides the arithmetic that the compiler knows. Memory is allocated in one step, whatever its size. `exit` is
// not here: it destroys what is global, and calls what was registered for that.
Names const cFunctions{"malloc", "free",  "aligned_alloc", "abort",           "_Exit",
                       "time",   "clock", "__assert_fail", "__errno_location"};
// Compiler builtins that do not only compute a number, which the compiler does not say about them.
Names const builtins{
    "__builtin_unreachable",     "__builtin_trap",           "__builtin_assume",         "__builtin_prefetch",
    "__builtin_launder",         "__builtin_debugtrap",      "__builtin_alloca",         "__builtin_operator_new",
    "__builtin_operator_delete", "__builtin_return_address", "__builtin_frame_address",  "__builtin_va_start",
    "__builtin_va_end",          "__builtin_va_copy",        "__builtin_assume_aligned", "__builtin_add_overflow",
    "__builtin_sub_overflow",    "__builtin_mul_overflow",   "__builtin_addressof"};

QualType withoutReference(QualType type) { return type.getNonReferenceType().getCanonicalType().getUnqualifiedType(); }

// the class in namespace std that `type` is, or null
CXXRecordDecl const *standardClass(QualType type) {
    type = withoutReference(type);
    CXXRecordDecl const *record = type->getAsCXXRecordDecl();
    if (!record)
        if (auto const *specialization = type->getAs<TemplateSpecializationType>())
            if (auto const *decl =
                    dyn_cast_or_null<ClassTemplateDecl>(specialization->getTemplateName().getAsTemplateDecl()))
                record = decl->getTemplatedDecl();
    return record && isInStd(record) ? record : nullptr;
}

bool isOneOf(CXXRecordDecl const *record, Names const &names) {
    return record && record->getIdentifier() && names.contains(record->getName());
}

// the template arguments that are types, also those in a pack; none for the template itself
std::vector<QualType> typeArguments(CXXRecordDecl const *record) {
    std::vector<QualType> types;
    auto const *instance = dyn_cast_or_null<ClassTemplateSpecializationDecl>(record);
    if (!instance)
        return types;
    auto collect = [&](this auto &&self, TemplateArgument const &argument) -> void {
        if (argument.getKind() == TemplateArgument::Type)
            types.push_back(argument.getAsType());
        else if (argument.getKind() == TemplateArgument::Pack)
            for (auto const &element : argument.pack_elements())
                self(element);
    };
    for (auto const &argument : instance->getTemplateArgs().asArray())
        collect(argument);
    return types;
}

bool isPlain(QualType type);
bool isPlainView(CXXRecordDecl const *record);

// whether going to the next element and reading one takes one step
bool isIterator(QualType type, bool randomAccess = false) {
    type = withoutReference(type);
    if (type->isPointerType())
        return !type->isFunctionPointerType();
    auto const *record = standardClass(type);
    if (isOneOf(record, randomAccessIterators))
        return true;
    if (isOneOf(record, nodeIterators))
        return !randomAccess;
    if (auto const *view = record ? dyn_cast<CXXRecordDecl>(record->getDeclContext()) : nullptr) // also its sentinel
        return isPlainView(view) && (!randomAccess || isOneOf(view, {"iota_view"}));
    auto const arguments = typeArguments(record);
    return isOneOf(record, iteratorAdapters) && !arguments.empty() && isIterator(arguments.front(), randomAccess);
}

// whether every operator on such a value takes one step: a number, a pointer, or a fixed number of those
bool isPlain(QualType type) {
    type = withoutReference(type);
    if (type->isDependentType())
        return false;
    if (type->isScalarType()) // also pointers, to members as well
        return true;
    auto const *record = standardClass(type);
    return isIterator(type) || (isOneOf(record, values) && std::ranges::all_of(typeArguments(record), isPlain));
}

// whether a view can go to any of its elements in one step
bool hasRandomAccess(QualType type) {
    auto const *record = standardClass(type);
    if (isOneOf(record, containers))
        return isOneOf(record, contiguous) || isOneOf(record, {"deque"});
    return isPlainView(record) && std::ranges::all_of(typeArguments(record), [](QualType argument) {
               return withoutReference(argument)->isScalarType() || isIterator(argument, true) ||
                      hasRandomAccess(argument);
           });
}

bool isPlainView(CXXRecordDecl const *record) {
    auto const arguments = typeArguments(record);
    if (!isOneOf(record, plainViews) || arguments.empty())
        return false;
    if (isOneOf(record, {"single_view"}))
        return std::ranges::all_of(arguments, isPlain);
    // the end of a view of a list, which the reverse of it starts at, may have to be searched for
    if (isOneOf(record, {"reverse_view"}))
        return isOneOf(standardClass(arguments.front()), {"ref_view"}) || hasRandomAccess(arguments.front());
    return std::ranges::all_of(arguments, [](QualType type) {
        auto const *base = standardClass(type);
        return isPlain(type) || isOneOf(base, containers) || isPlainView(base);
    });
}

bool isLock(CXXRecordDecl const *record) {
    return isOneOf(record, mutexes) ||
           (isOneOf(record, locks) &&
            std::ranges::all_of(typeArguments(record), [](auto t) { return isOneOf(standardClass(t), mutexes); }));
}

bool isFunctionPointer(QualType type) {
    type = withoutReference(type);
    return type->isFunctionType() || type->isFunctionPointerType() || type->isMemberFunctionPointerType();
}

// whether the arguments that say how a container works (how it compares and allocates) are from the standard library
// too, and not code of the user
bool hasStandardPolicies(CXXRecordDecl const *record) {
    auto const arguments = typeArguments(record);
    bool const isMap = record->getName().contains("map");
    return std::ranges::all_of(arguments | std::views::drop(isMap ? 2 : 1), [](QualType type) {
        auto const *policy = standardClass(type);
        // these only call the constructors and destructor of the elements, which do not depend on them
        if (isOneOf(policy, {"allocator", "default_delete"}))
            return true;
        return policy && std::ranges::all_of(typeArguments(policy), [](QualType argument) {
                   return isPlain(argument) || standardClass(argument);
               });
    });
}

} // namespace

// The type of what is in a range, or what an iterator points to. Null if that is not known.
export QualType elementType(QualType type, ASTContext const &ctx) {
    type = withoutReference(type);
    if (auto const *array = ctx.getAsArrayType(type))
        return array->getElementType();
    if (type->isPointerType())
        return type->getPointeeType();
    auto const *record = type->getAsCXXRecordDecl();
    if (!record || !record->hasDefinition() || !isInStd(record))
        return {};
    if (auto const arguments = typeArguments(record);
        (isIterator(type) || isOneOf(record, {"back_insert_iterator"})) && !arguments.empty())
        if (auto const element = elementType(arguments.front(), ctx); !element.isNull())
            return element;
    for (auto const *member : record->getDefinition()->lookup(DeclarationName(&ctx.Idents.get("value_type"))))
        if (auto const *alias = dyn_cast<TypedefNameDecl>(member))
            return alias->getUnderlyingType();
    for (auto const &base : record->getDefinition()->bases()) // for an iterator of `std::vector<bool>`
        if (auto const element = elementType(base.getType(), ctx); !element.isNull())
            return element;
    return {};
}

// What one call of a member function of an associative container does, see Library::associativeCall.
export struct AssociativeCall {
    // a function that the container is told to compare or to hash keys with
    struct Policy {
        QualType type;
        std::string_view name; // what the container calls that type
    };
    bool isTree = false;           // or else a hash table
    bool searches = false;         // by key; or else it is given an iterator
    bool visitsEqual = false;      // it also goes through all elements that are equal to the key
    std::vector<Policy> policies;  // all that it calls to find the place
    std::vector<QualType> keys;    // what it calls those with
    std::optional<QualType> made;  // what it makes from nothing, for a new key: `m[key]`
    bool areElementsCheap = false; // whether copying and destroying what it adds or removes is constant
};

export class Library {
  public:
    explicit Library(ASTContext const &ctx) : ctx_(ctx) {}

    // whether `decl` belongs to the standard library or another system header
    bool isSystem(Decl const *decl) const { return ctx_.getSourceManager().isInSystemHeader(decl->getLocation()); }

    // Whether a call to `fd` is known to take a constant time, whatever its arguments are. `arguments`: if they are
    // known.
    bool isConstant(FunctionDecl const *fd, std::vector<Expr const *> const &arguments = {}) const {
        if (fd->isTrivial() || fd->isConsteval()) // copies the bytes of a type or does nothing, or runs in the compiler
            return true;
        if (copiesFixedSize(fd, arguments))
            return true;
        if (isConstantBuiltin(fd))
            return true;
        if ((fd->isReplaceableGlobalAllocationFunction() && !(fd->hasBody() && !isSystem(fd))) ||
            fd->isReservedGlobalPlacementOperator())
            return true;
        if (!isSystem(fd)) // also if it adds something to namespace std
            return false;
        // vector instructions: each function is one of them, or a few
        if (fd->getIdentifier() && fd->getName().starts_with("_mm") && fd->hasAttrs() && fd->hasBody())
            return true;
        if (!isInStd(fd))
            return fd->isExternC() && fd->getIdentifier() && cFunctions.contains(fd->getName());
        auto const *method = dyn_cast<CXXMethodDecl>(fd);
        if (!method)
            return isConstantFunction(fd, nameOf(fd));
        CXXRecordDecl const *record = method->getParent();
        // function objects: `std::less<>{}`, and what `std::ranges::begin` is
        if (method->getOverloadedOperator() == OO_Call)
            return isConstantObject(method, record);
        if (isa<CXXConstructorDecl, CXXDestructorDecl>(method))
            return isConstantLifetime(method, record, arguments);
        return isConstantMember(method, record);
    }

    // What `fd` does, if it is proven that it finds, adds or removes by one key, or adds or removes one element: it is
    // a member of an associative container of the standard library, and one of the overloads below. All types that tell
    // these apart are compared with those that the container itself declares. Nothing is known of any other function,
    // such as those that are given a range, a list or a node.
    std::optional<AssociativeCall> associativeCall(FunctionDecl const *fd) const {
        auto const *method = dyn_cast<CXXMethodDecl>(fd);
        auto const *record = method ? dyn_cast<ClassTemplateSpecializationDecl>(method->getParent()) : nullptr;
        if (!record || !isSystem(fd) || !record->isInStdNamespace() || !isUnspecialized(record))
            return std::nullopt;
        bool const isTree = isOneOf(record, trees);
        if (!isTree && !isOneOf(record, hashTables))
            return std::nullopt;
        // in the debug mode of libstdc++, what a change costs also depends on all iterators that are in use
        if (auto const *space = dyn_cast<NamespaceDecl>(record->getDeclContext()->getEnclosingNamespaceContext());
            !space || space->getDeclName().getAsString() == "__debug")
            return std::nullopt;
        QualType const key = memberType(record, "key_type");
        QualType const value = memberType(record, "value_type");
        if (key.isNull() || value.isNull())
            return std::nullopt;
        QualType const mapped = memberType(record, "mapped_type"); // null for a set

        std::string const name = nameOf(fd);
        std::vector<QualType> given;
        for (auto const *parameter : fd->parameters())
            given.push_back(parameter->getType());
        auto isIteratorOf = [&](QualType type) {
            return !isSame(type, key) &&
                   (isSame(type, memberType(record, "iterator")) || isSame(type, memberType(record, "const_iterator")));
        };
        bool const isMulti = record->getName().contains("multi");
        bool const isGeneric = fd->isTemplateInstantiation() && fd->getPrimaryTemplate(); // takes other types
        AssociativeCall call;
        call.isTree = isTree;
        call.searches = true;
        call.keys = {key};
        bool changes = true;

        if (Names{"find", "contains", "count", "equal_range"}.contains(name) ||
            (isTree && Names{"lower_bound", "upper_bound"}.contains(name))) {
            if (given.size() != 1 || !(isGeneric || isSame(given[0], key)))
                return std::nullopt;
            changes = false;
            call.areElementsCheap = true; // it does nothing with them
            if (isGeneric)
                call.keys.push_back(given[0]);
            // a key of another type can be equal to several elements, also if those are not equal to each other
            call.visitsEqual = (isMulti || isGeneric) && (name == "count" || (name == "equal_range" && !isTree));
        } else if (name == "at") {
            if (given.size() != 1 || !isSame(given[0], key))
                return std::nullopt;
            changes = false;
            call.areElementsCheap = true;
        } else if (name == "operator[]") {
            if (given.size() != 1 || !isSame(given[0], key) || mapped.isNull())
                return std::nullopt;
            call.made = mapped;
            call.areElementsCheap = isCheapToMakeFrom(key, given);
        } else if (name == "erase") {
            if (given.size() != 1 || !(isSame(given[0], key) || isIteratorOf(given[0])))
                return std::nullopt;
            call.searches = isSame(given[0], key);
            // the table is only linked in one direction, so it looks for the element before this one
            call.visitsEqual = isMulti && (call.searches || !isTree);
            call.areElementsCheap = value.isDestructedType() == QualType::DK_none;
        } else if (Names{"insert", "emplace", "emplace_hint", "try_emplace", "insert_or_assign"}.contains(name)) {
            bool const canHaveHint = name != "emplace";
            if (canHaveHint && !given.empty() && isIteratorOf(given[0])) // which can be wrong: then it searches
                given.erase(given.begin());
            else if (name == "emplace_hint")
                return std::nullopt;
            if (name == "insert") {
                // A range or a list is not one element. The iterators of a range are given by value.
                if (given.size() != 1 || !given[0]->isReferenceType() || fd->getReturnType()->isVoidType() ||
                    !(isSame(given[0], value) || (!mapped.isNull() && isOneOf(standardClass(given[0]), {"pair"}))))
                    return std::nullopt;
                call.areElementsCheap = isCheapToStore(value, given);
            } else if (name == "emplace" || name == "emplace_hint") {
                call.areElementsCheap = isCheapToStore(value, given);
            } else {
                if (given.empty() || !isSame(given[0], key) || mapped.isNull())
                    return std::nullopt;
                call.areElementsCheap = isCheapToMakeFrom(key, {given[0]});
                given.erase(given.begin());
                if (given.empty())
                    call.made = mapped;
                else
                    call.areElementsCheap = call.areElementsCheap && isCheapToMakeFrom(mapped, given);
            }
        } else {
            return std::nullopt;
        }

        if (isTree) {
            if (call.searches)
                call.policies.push_back({memberType(record, "key_compare"), "key_compare"});
        } else { // a table can compute the hash of an element again, also to remove it
            call.policies.push_back({memberType(record, "hasher"), "hasher"});
            if (call.searches)
                call.policies.push_back({memberType(record, "key_equal"), "key_equal"});
        }
        if (std::ranges::any_of(call.policies, [](auto const &policy) { return policy.type.isNull(); }))
            return std::nullopt;
        // reading does not allocate, but the allocator decides what a pointer is
        auto const *allocator = standardClass(memberType(record, "allocator_type"));
        call.areElementsCheap =
            call.areElementsCheap && allocator && isUnspecialized(allocator) &&
            (isOneOf(allocator, {"allocator"}) || (!changes && isOneOf(allocator, {"polymorphic_allocator"})));
        return call;
    }

    // Whether calling an object of this class to compare or hash `keys` is constant: `std::less<>`, `std::hash<int>`.
    // With another type of its own, such as `std::less<std::string_view>`, it converts the keys to that first.
    bool isPlainPolicy(CXXRecordDecl const *record, std::vector<QualType> const &keys) const {
        auto const isNumberHere = [&](QualType type) { return isNumber(type); };
        return record && isInStd(record) && (isOneOf(record, operatorObjects) || isOneOf(record, {"hash"})) &&
               isFromLibrary(record) && std::ranges::all_of(typeArguments(record), isNumberHere) &&
               std::ranges::all_of(keys, isNumberHere);
    }

    // Whether copying, moving, assigning and destroying a `type` only copies its bytes. A constructor that is a
    // template, or that comes from a base, can be a better match than the one for a copy, and so can any other
    // assignment. It is not known then which one runs.
    bool isCheapToCopy(QualType type) const {
        if (isPlain(type))
            return true;
        if (auto const *record = standardClass(type); isOneOf(record, values)) // passes on what its parts are made from
            return std::ranges::all_of(typeArguments(record), [&](QualType part) { return isCheapToCopy(part); });
        type = withoutReference(type);
        auto const *record = type->getAsCXXRecordDecl();
        if (!record || !type.isTriviallyCopyableType(ctx_))
            return false;
        auto &names = ctx_.DeclarationNames;
        return std::ranges::all_of(record->lookup(names.getCXXConstructorName(ctx_.getCanonicalType(type))),
                                   [](NamedDecl const *decl) { return isa<CXXConstructorDecl>(decl); }) &&
               std::ranges::all_of(record->lookup(names.getCXXOperatorName(OO_Equal)), [](NamedDecl const *decl) {
                   auto const *method = dyn_cast<CXXMethodDecl>(decl);
                   return method && method->isDefaulted();
               });
    }

    // Whether `fd` makes or reads a view, or asks a range for its begin, end or size: a member of a view or of its
    // iterators, an adaptor from `std::views`, or a function such as `std::ranges::empty`. That is not always constant.
    static bool isOfView(FunctionDecl const *fd) {
        if (!isInStd(fd))
            return false;
        for (DeclContext const *dc = fd->getLexicalDeclContext(); dc; dc = dc->getParent()) { // also of a friend
            if (auto const *record = dyn_cast<CXXRecordDecl>(dc); record && isView(record))
                return true;
            if (auto const *space = dyn_cast<NamespaceDecl>(dc); space && space->getDeclName().getAsString() == "views")
                return true;
        }
        auto const *method = dyn_cast<CXXMethodDecl>(fd);
        return accessors.contains(method ? nameOfObject(method->getParent()) : nameOf(fd));
    }

    // `std::ranges::min({a, b})` for numbers, with `arguments` that start with the object: the list is written in the
    // call. One in a variable can have any length.
    static bool isMinimumOfWritten(FunctionDecl const *fd, std::vector<Expr const *> const &arguments) {
        auto const *method = dyn_cast<CXXMethodDecl>(fd);
        return method && method->getOverloadedOperator() == OO_Call && isInStd(fd) &&
               Names{"min", "max", "minmax"}.contains(nameOfObject(method->getParent())) && arguments.size() > 1 &&
               isListOfPlain(arguments[1]->getType()) &&
               isa<CXXStdInitializerListExpr>(arguments[1]->IgnoreParenImpCasts()) &&
               std::ranges::all_of(arguments | std::views::drop(2), [](Expr const *argument) {
                   return isOperatorObject(standardClass(argument->getType()));
               });
    }

    // Whether handling one element is constant: `areCompared` if the elements are also compared or computed with, and
    // not only copied.
    bool isCheapElement(QualType type, bool areCompared) const {
        return !type.isNull() && !type->isDependentType() &&
               (isPlain(type) || (!areCompared && type.isTriviallyCopyableType(ctx_)));
    }

    // whether going through this range, or on with this iterator, takes one step per element
    static bool isPlainRange(QualType type) {
        type = withoutReference(type);
        return type->isArrayType() || isIterator(type) || isInserter(type) ||
               (isOneOf(standardClass(type), containers) && hasStandardPolicies(standardClass(type)));
    }

    // whether adding an element to a container of this type is constant, unlike in a tree
    static bool isGrowing(QualType type) { return isOneOf(standardClass(type), growing); }

    // a string or a view of one that compares and allocates in the way of the standard library
    static bool isPlainString(CXXRecordDecl const *record) {
        return record && isInStd(record) && isOneOf(record, {"basic_string", "basic_string_view"}) &&
               hasStandardPolicies(record);
    }
    static bool isPlainValue(QualType type) { return isPlain(type); }
    // a class without data, such as an execution policy or `std::unreachable_sentinel`
    static bool isTag(QualType type) {
        auto const *record = standardClass(type);
        return record && record->hasDefinition() && record->isEmpty() && typeArguments(record).size() <= 1;
    }

    // whether calling an object of this class only applies an operator to what it is called with: `std::less<>{}`
    static bool isOperatorObject(CXXRecordDecl const *record) {
        return record && isInStd(record) && (isOneOf(record, operatorObjects) || isOneOf(record, {"identity"}));
    }

    // whether an object of this class only keeps what it is constructed with, without calling it
    static bool isStorage(CXXRecordDecl const *record) {
        return record && isInStd(record) &&
               (isOneOf(record, containers) || isOneOf(record, values) || isOneOf(record, holders) ||
                isTypeErased(record));
    }

    // whether this function only makes a value of what it is given
    static bool isMaker(FunctionDecl const *fd) {
        return isInStd(fd) && Names{"make_pair", "make_tuple", "make_optional"}.contains(nameOf(fd));
    }

    // whether an object of this class calls whatever it was given, which its type does not tell
    static bool isTypeErased(CXXRecordDecl const *record) {
        static Names const erased{"function",
                                  "move_only_function",
                                  "copyable_function",
                                  "function_ref",
                                  "_Bind",
                                  "_Bind_result",
                                  "_Bind_front",
                                  "_Bind_back",
                                  "_Mem_fn",
                                  "_Not_fn",
                                  "reference_wrapper",
                                  "packaged_task",
                                  "__bind",
                                  "__mem_fn",
                                  "__not_fn_t",
                                  "_Mem_fn_base"};
        return record && isInStd(record) && isOneOf(record, erased);
    }

  private:
    ASTContext const &ctx_;

    // `memcpy(to, from, sizeof(T))`, also in an assignment operator that the compiler writes
    bool copiesFixedSize(FunctionDecl const *fd, std::vector<Expr const *> const &arguments) const {
        std::string name = fd->getBuiltinID() == 0 ? "" : ctx_.BuiltinInfo.getName(fd->getBuiltinID());
        if (name.starts_with("__builtin_"))
            name.erase(0, 10);
        if (!Names{"memcpy", "memmove", "memset"}.contains(name) || arguments.size() != 3)
            return false;
        auto const *size = arguments[2]->IgnoreParenImpCasts();
        return isa<UnaryExprOrTypeTraitExpr>(size) || // sizeof
               (!size->isValueDependent() && size->isIntegerConstantExpr(ctx_));
    }

    // whether copying, moving and destroying it is: a fixed number of values that need no code of their own for that
    bool isCheapValue(CXXRecordDecl const *record) const {
        return isOneOf(record, values) && std::ranges::all_of(typeArguments(record), [&](QualType type) {
                   return !type->isDependentType() && (isPlain(type) || type.isTriviallyCopyableType(ctx_));
               });
    }

    static bool isSame(QualType a, QualType b) {
        return !a.isNull() && !b.isNull() && withoutReference(a) == withoutReference(b);
    }

    // whether the class is made from the template itself, and not from a specialization, which can be the user's
    bool isUnspecialized(CXXRecordDecl const *record) const {
        auto const *instance = dyn_cast<ClassTemplateSpecializationDecl>(record);
        return instance && !instance->isExplicitSpecialization() &&
               isa_and_nonnull<ClassTemplateDecl>(
                   instance->getSpecializedTemplateOrPartial().dyn_cast<ClassTemplateDecl *>()) &&
               ctx_.getSourceManager().isInSystemHeader(record->getLocation());
    }

    // Whether this class of namespace std is the library's own, and not a specialization by someone else, which can be
    // in a system header too: it is written in the same file as the template.
    bool isFromLibrary(CXXRecordDecl const *record) const {
        if (!isSystem(record))
            return false;
        auto const *instance = dyn_cast<ClassTemplateSpecializationDecl>(record);
        if (!instance)
            return true;
        auto const *pattern = instance->getTemplateInstantiationPattern(); // null for a full specialization
        // any header can declare them again
        auto const *written = (pattern ? pattern : record)->getDefinition();
        auto const *primary = instance->getSpecializedTemplate()->getTemplatedDecl()->getDefinition();
        auto const &sources = ctx_.getSourceManager();
        auto const fileOf = [&](Decl const *decl) { // also if the input is preprocessed already
            auto const place = sources.getPresumedLoc(decl->getLocation());
            return place.isValid() ? std::string{place.getFilename()} : std::string{};
        };
        return written && primary && fileOf(written) == fileOf(primary);
    }

    // Whether the operators that compare such values are those of the language or the standard library: for numbers,
    // pointers, a fixed number of numbers, and enums that have no operators of their own. For a pair of anything else,
    // operators can be found next to the types that it is made of.
    bool isNumber(QualType type) const {
        auto const isBuiltIn = [](this auto &&self, QualType part) -> bool {
            part = withoutReference(part);
            auto const *record = standardClass(part);
            return part->isFundamentalType() ||
                   (isOneOf(record, values) && std::ranges::all_of(typeArguments(record), self));
        };
        type = withoutReference(type);
        if (auto const *enumeration = type->getAs<EnumType>())
            return !canHaveOperators(enumeration->getDecl());
        return type->isScalarType() || isBuiltIn(type);
    }

    // Whether a function that compares can apply to this enum: one that has it as a parameter, or any template. Only
    // functions in the namespace of the enum can be found; those around it are included to stay on the safe side.
    bool canHaveOperators(EnumDecl const *enumeration) const {
        auto const applies = [&](NamedDecl const *decl) {
            auto const *fd = dyn_cast<FunctionDecl>(decl->getUnderlyingDecl());
            return !fd || !allParameters(fd, [&](QualType type) {
                return !ctx_.hasSameType(withoutReference(type), ctx_.getCanonicalTagType(enumeration));
            });
        };
        for (DeclContext const *dc = enumeration->getDeclContext(); dc; dc = dc->getParent()) {
            dc = dc->getEnclosingNamespaceContext();
            for (auto const op :
                 {OO_Less, OO_Greater, OO_LessEqual, OO_GreaterEqual, OO_EqualEqual, OO_ExclaimEqual, OO_Spaceship})
                if (std::ranges::any_of(dc->lookup(ctx_.DeclarationNames.getCXXOperatorName(op)), applies))
                    return true;
        }
        return false;
    }

    // the type that `record` itself declares as `name`, or null
    QualType memberType(CXXRecordDecl const *record, llvm::StringRef name) const {
        for (auto const *member : record->lookup(DeclarationName(&ctx_.Idents.get(name))))
            if (auto const *alias = dyn_cast<TypedefNameDecl>(member))
                return alias->getUnderlyingType();
        return {};
    }

    // whether making a `type` from values of the types `given`, and destroying it, is constant: from numbers, or as a
    // copy
    bool isCheapToMakeFrom(QualType type, std::vector<QualType> const &given) const {
        if (isPlain(type))
            return std::ranges::all_of(given, isPlain);
        return given.size() == 1 && isSame(given[0], type) && isCheapToCopy(type);
    }

    // the same for an element of a container, which can be a pair that is made from its two parts, or from another pair
    bool isCheapToStore(QualType element, std::vector<QualType> given) const {
        if (isCheapToMakeFrom(element, given))
            return true;
        if (auto const *pair = given.size() == 1 ? standardClass(given[0]) : nullptr; isOneOf(pair, {"pair"}))
            given = typeArguments(pair);
        auto const *record = standardClass(element);
        auto const parts = typeArguments(record);
        return isOneOf(record, {"pair"}) && parts.size() == given.size() &&
               std::ranges::all_of(std::views::zip(parts, given), [&](auto const &both) {
                   return isCheapToMakeFrom(std::get<0>(both), {std::get<1>(both)});
               });
    }

    // Whether making a `type` from the parameters of `fd` is constant. A number can say how large it has to be, unless
    // it is a number itself; a copy of another one is as large as its type says.
    bool isCheapToMake(QualType type, FunctionDecl const *fd) const {
        if (type->isDependentType() || type->isArrayType())
            return false;
        if (isPlain(type))
            return allParameters(fd, isPlain);
        auto const *record = type->getAsCXXRecordDecl();
        if (fd->getNumParams() == 0)
            return record && record->hasDefinition() && record->hasTrivialDefaultConstructor();
        return fd->getNumParams() == 1 && isSame(fd->getParamDecl(0)->getType(), type) &&
               type.isTriviallyCopyableType(ctx_);
    }

    // whether a pair, tuple or optional is made of copies of the parameters of `fd`
    bool isMadeOfCopies(CXXRecordDecl const *record, FunctionDecl const *fd) const {
        auto const elements = typeArguments(record);
        auto const isElement = [&](QualType type) {
            return std::ranges::any_of(elements, [&](QualType element) { return isSame(type, element); });
        };
        return isCheapValue(record) && fd->getNumParams() == elements.size() &&
               allParameters(fd, [&](QualType type) { return isPlain(type) || isElement(type); }) &&
               std::ranges::all_of(elements, [&](QualType element) {
                   return isPlain(element) || !allParameters(fd, [&](QualType type) { return !isSame(type, element); });
               });
    }

    // whether destroying a `unique_ptr` only frees memory
    static bool isCheapPointer(CXXRecordDecl const *record) {
        auto const elements = typeArguments(record);
        return isOneOf(record, {"unique_ptr"}) && !elements.empty() && hasStandardPolicies(record) &&
               !elements.front()->isDependentType() && !elements.front()->isIncompleteType() &&
               elements.front().isDestructedType() == QualType::DK_none;
    }

    static std::string nameOf(FunctionDecl const *fd) { return fd->getDeclName().getAsString(); }

    // `std::ranges::begin` is an object of the class `_Begin`, or `__begin::__fn`: the name without that
    static std::string nameOfObject(CXXRecordDecl const *record) {
        std::string name = record->getNameAsString();
        if (name == "__fn")
            if (auto const *outer = dyn_cast<NamedDecl>(record->getDeclContext()))
                name = outer->getNameAsString();
        name.erase(0, name.find_first_not_of('_'));
        if (name.ends_with("_fn"))
            name.resize(name.size() - 3);
        std::ranges::transform(name, name.begin(), [](unsigned char c) { return std::tolower(c); });
        return name;
    }

    // whether this class of the standard library is a view: all of them have this base
    static bool isView(CXXRecordDecl const *record) {
        if (isOneOf(record, {"view_interface", "view_base"}))
            return true;
        return record->hasDefinition() && std::ranges::any_of(record->bases(), [](CXXBaseSpecifier const &base) {
                   auto const *parent = standardClass(base.getType());
                   return parent && isView(parent);
               });
    }

    // adds to the end of a container that only has to copy the element
    static bool isInserter(QualType type) {
        auto const *record = standardClass(type);
        auto const arguments = typeArguments(record);
        if (!isOneOf(record, {"back_insert_iterator"}) || arguments.empty())
            return false;
        auto const *container = standardClass(arguments.front());
        return isOneOf(container, growing) && hasStandardPolicies(container);
    }

    bool isConstantBuiltin(FunctionDecl const *fd) const {
        unsigned const id = fd->getBuiltinID();
        if (id == 0)
            return false;
        auto const &info = ctx_.BuiltinInfo;
        // What only depends on the values of its arguments, and does not read memory, computes a number. Those for one
        // processor are single instructions.
        if (info.isTSBuiltin(id) || info.isConst(id) || info.isConstWithoutErrnoAndExceptions(id) ||
            info.isConstWithoutExceptions(id))
            return true;
        std::string const name = info.getName(id);
        return builtins.contains(name) || name.starts_with("__atomic_") || name.starts_with("__c11_atomic_") ||
               name.starts_with("__sync_");
    }

    static bool allParameters(FunctionDecl const *fd, auto const &condition) {
        return std::ranges::all_of(fd->parameters(),
                                   [&](ParmVarDecl const *parameter) { return condition(parameter->getType()); });
    }

    static bool isListOfPlain(QualType type) {
        auto const *record = standardClass(type);
        return isOneOf(record, {"initializer_list"}) && std::ranges::all_of(typeArguments(record), isPlain);
    }

    // `parameters`: those of `fd`, which can be a call operator
    bool isConstantFunction(FunctionDecl const *fd, std::string const &name) const {
        if (casts.contains(name))
            return name != "move" || fd->getNumParams() == 1; // the other one is an algorithm
        if (accessors.contains(name))
            return allParameters(fd, [](QualType type) {
                auto const *record = standardClass(type);
                return withoutReference(type)->isArrayType() || isOneOf(record, containers) || isPlainView(record);
            });
        if (iteratorSteps.contains(name))
            return allParameters(fd, [](QualType type) {
                return isIterator(type, true) || withoutReference(type)->isIntegralOrEnumerationType();
            });
        if (name == "swap" && allParameters(fd, isMovable))
            return true;
        // `min({a, b, c})`: the list is written out
        if ((name == "min" || name == "max" || name == "minmax") && fd->getNumParams() == 1)
            return allParameters(fd, isListOfPlain);
        if (name == "make_unique" || name == "make_shared") {
            auto const made = typeArguments(standardClass(fd->getReturnType()));
            return !made.empty() && isCheapToMake(made.front(), fd);
        }
        if (isMaker(fd))
            return fd->getNumParams() > 0 &&
                   allParameters(fd,
                                 [&](QualType type) {
                                     return isPlain(type) || withoutReference(type).isTriviallyCopyableType(ctx_);
                                 }) &&
                   (name != "make_optional" || isMadeOfCopies(standardClass(fd->getReturnType()), fd));
        bool const compares = name == "min" || name == "max" || name == "minmax" || name == "clamp";
        if (arithmetic.contains(name) || fd->getLiteralIdentifier())
            return fd->getNumParams() > 0 &&
                   allParameters(fd,
                                 [&](QualType type) {
                                     return isPlain(type) || (compares && isOperatorObject(standardClass(type)));
                                 }) &&
                   !(compares && std::ranges::any_of(fd->parameters(), [](ParmVarDecl const *parameter) {
                         return isFunctionPointer(parameter->getType()); // which is called to compare
                     }));
        // `p != nullptr` only compares pointers, and the type of a bitset says how large it is
        if (fd->isOverloadedOperator())
            return allParameters(fd, [](QualType type) {
                return isPlain(type) || isOneOf(standardClass(type), pointers) ||
                       isOneOf(standardClass(type), {"bitset"});
            });
        if (name == "make_exception_ptr") // which copies what it is given
            return allParameters(
                fd, [](QualType type) { return isPlain(type) || isOneOf(standardClass(type), exceptions); });
        // the last one ends the program, like `__assert_fail`
        return name == "current_exception" || name == "uncaught_exceptions" || name == "__glibcxx_assert_fail";
    }

    // whether what `type` has can be handed over in one step
    static bool isMovable(QualType type) {
        auto const *record = standardClass(type);
        return isPlain(type) ||
               (isOneOf(record, containers) && !isOneOf(record, {"array"}) && hasStandardPolicies(record));
    }

    // a call of an object of the class `record`
    bool isConstantObject(CXXMethodDecl const *method, CXXRecordDecl const *record) const {
        if (!record->getIdentifier())
            return false;
        if (record->getName() == "identity")
            return true;
        if (operatorObjects.contains(record->getName()))
            return allParameters(method, isPlain);
        // `std::ranges::begin` is an object of the class `_Begin`, or `__begin::__fn`
        std::string name = record->getNameAsString();
        auto const *space = dyn_cast<NamespaceDecl>(record->getDeclContext());
        if (space && space->getDeclName().getAsString() == "views" && name.starts_with('_')) {
            name.erase(0, 1);
            std::ranges::transform(name, name.begin(), [](unsigned char c) { return std::tolower(c); });
            bool const isSingle = name == "single"; // which holds what it is given
            return viewMakers.contains(name) && allParameters(method, [&](QualType type) {
                       auto const *range = standardClass(type);
                       return isPlain(type) || isPlainView(range) ||
                              (isOneOf(range, containers) && type->isLValueReferenceType() && !isSingle);
                   });
        }
        name = nameOfObject(record);
        return (accessors.contains(name) || iteratorSteps.contains(name)) && isConstantFunction(method, name);
    }

    // a constructor or destructor
    bool isConstantLifetime(CXXMethodDecl const *method, CXXRecordDecl const *record,
                            std::vector<Expr const *> const &arguments) const {
        QualType const type = ctx_.getCanonicalTagType(record);
        auto const elements = typeArguments(record);
        auto const areTrivial = [&](auto const &types) {
            return std::ranges::all_of(
                types, [&](QualType t) { return !t->isDependentType() && t.isDestructedType() == QualType::DK_none; });
        };
        if (isa<CXXDestructorDecl>(method)) {
            if (isPlain(type) || isLock(record) || isOneOf(record, exceptions) ||
                isOneOf(record, {"allocator", "reference_wrapper"})) // not `exception_ptr`, which can hold anything
                return true;
            if (isOneOf(record, contiguous))
                return hasStandardPolicies(record) && !elements.empty() && areTrivial(elements | std::views::take(1));
            return isCheapPointer(record) || isCheapValue(record) ||
                   (isOneOf(record, {"optional", "variant", "tuple", "pair"}) && areTrivial(elements));
        }
        auto const *constructor = cast<CXXConstructorDecl>(method);
        if (constructor->isCopyOrMoveConstructor() || method->getNumParams() == 0) {
            // the values that it starts with can have constructors of their own
            bool const isEmpty = method->getNumParams() == 0 && !isOneOf(record, {"optional"});
            if ((isCheapValue(record) && (!isEmpty || std::ranges::all_of(elements, isPlain))) || isPlainView(record))
                return true;
        } else if (isPlainView(record) && isOneOf(record, {"iota_view", "subrange", "ref_view"})) {
            return true;
        }
        if (isInserter(type) || isMadeOfCopies(record, method))
            return true;
        if (isOneOf(record, atomics) && std::ranges::all_of(elements, isPlain) && allParameters(method, isPlain))
            return true;
        if (isPlain(type))
            return allParameters(method, [](QualType t) { return isPlain(t) || isTag(t); });
        if (isLock(record) || isOneOf(record, {"allocator", "reference_wrapper", "exception_ptr"}))
            return true;
        if (isOneOf(record, exceptions) && (constructor->isCopyOrMoveConstructor() || method->getNumParams() == 0))
            return true;
        bool const isContainer = isOneOf(record, containers) && !isOneOf(record, {"array"});
        bool const isPointer = isOneOf(record, pointers);
        // empty, or taking over what another one has
        if (isContainer && hasStandardPolicies(record) &&
            (constructor->isMoveConstructor() || allParameters(method, [](QualType t) { return isAllocator(t); })))
            return true;
        if (isPointer && allParameters(method, [&](QualType t) { // a pointer, or another one of these
                return isPlain(t) || isOneOf(standardClass(t), holders) ||
                       isOneOf(standardClass(t), {"default_delete"});
            }))
            return true;
        // empty; a number can be what the value is constructed from
        if (isOneOf(record, {"optional", "function"}) && allParameters(method, [](QualType t) {
                return withoutReference(t)->isNullPtrType() || isOneOf(standardClass(t), {"nullopt_t"});
            }))
            return true;
        if (isOneOf(record, views)) // from a pointer and a size, or a container
            return allParameters(method,
                                 [&](QualType t) {
                                     return isPlain(t) || withoutReference(t)->isArrayType() ||
                                            isOneOf(standardClass(t), contiguous);
                                 }) &&
                   (method->getNumParams() != 1 || !method->getParamDecl(0)->getType()->isPointerType() ||
                    areLiterals(arguments));
        // all that it depends on is written in the code: `std::string{"text"}`
        return areLiterals(arguments) && (isOneOf(record, exceptions) || isOneOf(record, {"basic_string"}));
    }

    static bool isAllocator(QualType type) { return isOneOf(standardClass(type), {"allocator"}); }

    static bool areLiterals(std::vector<Expr const *> const &arguments) {
        return !arguments.empty() && std::ranges::all_of(arguments, [](Expr const *argument) {
            while (true) {
                argument = argument->IgnoreImplicit()->IgnoreParenImpCasts();
                auto const *construct = dyn_cast<CXXConstructExpr>(argument); // a string made for a parameter
                if (!construct || construct->getNumArgs() == 0)
                    break;
                if (construct->getNumArgs() > 1 && !isa<CXXDefaultArgExpr>(construct->getArg(1)))
                    break;
                argument = construct->getArg(0);
            }
            return isa<StringLiteral, IntegerLiteral, CharacterLiteral, CXXDefaultArgExpr>(argument);
        });
    }

    bool isConstantMember(CXXMethodDecl const *method, CXXRecordDecl const *record) const {
        std::string const name = nameOf(method);
        auto const elements = typeArguments(record);
        QualType const type = ctx_.getCanonicalTagType(record);
        if (isPlainView(record))
            return containerObservers.contains(name) || method->isOverloadedOperator() ||
                   isa<CXXConversionDecl>(method);
        if (isCheapValue(record) &&
            (name == "reset" || method->isCopyAssignmentOperator() || method->isMoveAssignmentOperator()))
            return true;
        if (isOneOf(record, {"type_info"}))
            return name == "name";
        if (isIterator(type) || isOneOf(record, nodeIterators))
            return method->isOverloadedOperator() || name == "base";
        if (isInserter(type)) // assigning to it adds an element
            return name != "operator=" || isCheapElement(elementType(type, ctx_), false);
        if (isOneOf(record, adaptors))
            return elements.size() > 1 && isOneOf(standardClass(elements[1]), growing) &&
                   hasStandardPolicies(standardClass(elements[1])) && adaptorMembers.contains(name) &&
                   isCheapElement(elements.front(), false);
        if (isOneOf(record, containers)) {
            if (containerObservers.contains(name) && method->getNumParams() == 0)
                return true;
            if ((name == "operator[]" || name == "at" || name == "test") &&
                (isOneOf(record, contiguous) || isOneOf(record, {"deque"})))
                return true;
            if (isOneOf(record, views)) // a part of it; assigning one only copies the pointer
                return Names{"substr", "subspan", "first", "last", "remove_prefix", "remove_suffix", "operator="}
                    .contains(name);
            if (isa<CXXConversionDecl>(method)) // a string as a view
                return isOneOf(standardClass(cast<CXXConversionDecl>(method)->getConversionType()), views);
            if (!hasStandardPolicies(record))
                return false;
            if (name == "swap")
                return !isOneOf(record, {"array"});
            bool const isTrivial = !elements.empty() && !elements.front()->isDependentType() &&
                                   elements.front().isDestructedType() == QualType::DK_none;
            if (name == "clear" || (name == "operator=" && method->isMoveAssignmentOperator()))
                return isTrivial && isOneOf(record, contiguous) && !isOneOf(record, {"array", "bitset"});
            if (amortized.contains(name))
                return !elements.empty() && isCheapElement(elements.front(), false);
            if (isOneOf(record, {"list"}) && name == "erase") // of one element
                return isTrivial && method->getNumParams() == 1;
            // with more freedom in how the element is made
            return (name == "emplace_back" || name == "emplace_front") && !elements.empty() &&
                   isCheapToMake(elements.front(), method);
        }
        if (isOneOf(record, holders) && ((holderObservers.contains(name) && method->getNumParams() == 0) ||
                                         (isa<CXXConversionDecl>(method) && !isOneOf(record, {"expected"}))))
            return true;
        if (isOneOf(record, pointers) && (name == "swap" || name == "operator[]"))
            return true;
        if (isCheapPointer(record) && (name == "reset" || name == "operator="))
            return true;
        if (isOneOf(record, atomics))
            return (atomicOperations.contains(name) || method->isOverloadedOperator() ||
                    isa<CXXConversionDecl>(method)) &&
                   std::ranges::all_of(elements, isPlain);
        if (isLock(record))
            return Names{"lock", "unlock", "try_lock", "owns_lock", "lock_shared", "unlock_shared"}.contains(name);
        if (isOneOf(record, exceptions))
            return name == "what" || name == "operator=";
        if (record->getIdentifier() && record->getName() == "numeric_limits")
            return true;
        // the number that a distribution or generator makes takes a varying time, so those are not here
        return isPlain(type) &&
               (valueMembers.contains(name) || method->isOverloadedOperator() || isa<CXXConversionDecl>(method)) &&
               allParameters(method, isPlain);
    }
};

} // namespace csa
