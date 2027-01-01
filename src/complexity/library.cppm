// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What is known about functions whose code is not analyzed: which ones are constant, and which ones find an element of
// an associative container. This is a list of what is known, with a rule for each group. Whatever it does not mention
// is not constant, as far as the analysis can tell.
module;

#include "clang/AST/ASTContext.h"
#include "clang/AST/Attr.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/StmtCXX.h"
#include "clang/AST/Type.h"
#include "clang/Basic/Builtins.h"
#include "clang/Basic/SourceManager.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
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

// the template arguments that are types, also those in a pack; none for the template itself
export std::vector<QualType> typeArguments(CXXRecordDecl const *record) {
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
// Copying one of these goes through its elements and nothing else. Not the ones with a hash: they also copy a table
// that can be much larger than the number of elements.
Names const copiedByElement{"vector", "basic_string", "deque",    "list", "forward_list",
                            "map",    "multimap",     "multiset", "set"};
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
    "min", "max", "minmax", "clamp", "exchange", "cmp_equal", "cmp_not_equal", "cmp_less", "cmp_greater",
    "cmp_less_equal", "cmp_greater_equal", "in_range", "duration_cast", "time_point_cast", "is_eq", "is_neq", "is_lt",
    "is_lteq", "is_gt", "is_gteq"};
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

// Whether such a value is a number, an enum, a pointer, or a fixed number of those: copying it takes one step, and so
// does every operator on it, unless the user wrote that for an enum, see Library::hasConstantOperators.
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

// Adds `type` to `operands`, for a value or a written list of values, and the types of its parts: the library can apply
// an operator to each of those. An iterator has no parts, unless it counts up by itself.
void collectOperands(QualType type, std::vector<QualType> &operands) {
    type = withoutReference(type);
    if (isPlain(type) && !std::ranges::contains(operands, type))
        operands.push_back(type);
    auto const *record = standardClass(type);
    if (auto const *view = record ? dyn_cast<CXXRecordDecl>(record->getDeclContext()) : nullptr) // of its iterator
        record = view;
    if (isOneOf(record, {"iota_view"})) // it also goes on by a number of steps
        collectOperands(record->getASTContext().IntTy, operands);
    bool const isComputed = isOneOf(record, values) || isOneOf(record, {"iota_view", "initializer_list"});
    if (isComputed || isOneOf(record, plainViews) || isOneOf(record, iteratorAdapters))
        for (QualType const argument : typeArguments(record))
            if (isComputed || !argument->isScalarType())
                collectOperands(argument, operands);
}

// Whether a value of one scalar type can be converted to another one. An enum is only made from itself, and one with a
// scope is not converted to anything else.
bool isConverted(QualType from, QualType to) {
    if (from == to)
        return true;
    if (!from->isScalarType() || from->isScopedEnumeralType() || to->isEnumeralType())
        return false;
    if (to->isBooleanType())
        return true;
    if (to->isArithmeticType())
        return from->isArithmeticType() || from->isEnumeralType();
    bool const isPointer = to->isPointerType() || to->isMemberPointerType();
    if (!isPointer || from->isNullPtrType())
        return isPointer;
    if (to->isMemberPointerType() || !from->isPointerType())
        return to->isMemberPointerType() && from->isMemberPointerType();
    QualType const source = from->getPointeeType();
    QualType const target = to->getPointeeType();
    auto const *derived = source->getAsCXXRecordDecl();
    auto const *base = target->getAsCXXRecordDecl();
    return ASTContext::hasSameUnqualifiedType(source, target) || target->isVoidType() || target->isPointerType() ||
           (source->isFunctionType() && target->isFunctionType()) ||
           (derived && base && derived->hasDefinition() && derived->isDerivedFrom(base));
}

// Whether a parameter of type `parameter` can get one of `operands`, as it is or converted.
bool canTake(QualType parameter, std::vector<QualType> const &operands) {
    QualType const type = withoutReference(parameter);
    if (std::ranges::contains(operands, type))
        return true;
    if (type->isScalarType())
        return std::ranges::any_of(operands, [&](QualType operand) { return isConverted(operand, type); });
    auto const *record = type->getAsCXXRecordDecl();
    if (!record || !record->hasDefinition() ||
        (parameter->isLValueReferenceType() && !parameter.getNonReferenceType().isConstQualified()))
        return false;
    auto const isValue = [](QualType value) { return isOneOf(standardClass(value), values); };
    if (isValue(type) && std::ranges::any_of(operands, isValue)) // such as one ordering from another
        return true;
    if (std::ranges::any_of(operands, [&](QualType operand) {
            auto const *given = operand->getAsCXXRecordDecl();
            return given && given->hasDefinition() && given->isDerivedFrom(record);
        }))
        return true;
    auto &names = record->getASTContext().DeclarationNames;
    auto const constructors = names.getCXXConstructorName(record->getASTContext().getCanonicalTagType(record));
    return std::ranges::any_of(record->lookup(constructors), [&](NamedDecl const *member) {
        auto const *constructor = dyn_cast_or_null<CXXConstructorDecl>(member->getUnderlyingDecl()->getAsFunction());
        if (!constructor || constructor->isExplicit() || constructor->getMinRequiredArguments() > 1)
            return false;
        if (constructor->getNumParams() == 0)
            return constructor->isVariadic();
        QualType const from = withoutReference(constructor->getParamDecl(0)->getType());
        return from->isDependentType() || std::ranges::contains(operands, from) ||
               (isPlain(from) && canTake(from, operands));
    });
}

std::vector<QualType> parameterTypes(FunctionDecl const *fd) {
    return fd->parameters() | std::views::transform([](ParmVarDecl const *parameter) { return parameter->getType(); }) |
           std::ranges::to<std::vector>();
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
    bool isTree = false;      // or else a hash table
    bool searches = false;    // by key; or else it is given an iterator
    bool visitsEqual = false; // it also goes through all elements that are equal to the key
    QualType made = {};       // the type of what it makes from nothing, for a new key: `m[key]`
};

export class Library {
  public:
    // `isConstantOperator`: whether an operator or conversion of the user is known to be constant
    Library(ASTContext const &ctx, std::function<bool(FunctionDecl const *)> isConstantOperator)
        : ctx_(ctx), isConstantOperator_(std::move(isConstantOperator)) {}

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
        if (!hasConstantSteps(fd))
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
        // in the debug mode of libstdc++, what a change costs also depends on all iterators that are in use
        if (auto const *space = dyn_cast<NamespaceDecl>(record->getDeclContext()->getEnclosingNamespaceContext());
            !space || space->getDeclName().getAsString() == "__debug")
            return std::nullopt;
        bool const isTree = isOneOf(record, trees);
        if (!isTree && !isOneOf(record, hashTables))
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
        auto const isIteratorOf = [&](QualType type) {
            return !isSame(type, key) &&
                   (isSame(type, memberType(record, "iterator")) || isSame(type, memberType(record, "const_iterator")));
        };
        bool const isMulti = record->getName().contains("multi");
        bool const isGeneric = fd->isTemplateInstantiation() && fd->getPrimaryTemplate(); // takes other types
        AssociativeCall call{.isTree = isTree, .searches = true};

        if (Names{"find", "contains", "count", "equal_range"}.contains(name) ||
            (isTree && Names{"lower_bound", "upper_bound"}.contains(name))) {
            if (given.size() != 1 || !(isGeneric || isSame(given[0], key)))
                return std::nullopt;
            // a key of another type can be equal to several elements, also if those are not equal to each other
            if (isTree && isGeneric && name == "equal_range") // goes through those
                return std::nullopt;
            call.visitsEqual = (isMulti || isGeneric) && (name == "count" || (name == "equal_range" && !isTree));
        } else if (name == "at") {
            if (given.size() != 1 || !isSame(given[0], key))
                return std::nullopt;
        } else if (name == "operator[]") {
            if (given.size() != 1 || !isSame(given[0], key) || mapped.isNull())
                return std::nullopt;
            call.made = mapped;
        } else if (name == "erase") {
            if (given.size() != 1 || !(isSame(given[0], key) || isIteratorOf(given[0])))
                return std::nullopt;
            call.searches = isSame(given[0], key);
            // the table is only linked in one direction, so it looks for the element before this one
            call.visitsEqual = isMulti && (call.searches || !isTree);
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
            } else if (name == "try_emplace" || name == "insert_or_assign") {
                if (given.empty() || !isSame(given[0], key) || mapped.isNull())
                    return std::nullopt;
                if (given.size() == 1)
                    call.made = mapped;
            }
        } else {
            return std::nullopt;
        }
        return call;
    }

    // Whether `fd` makes or reads a view, or asks a range for its begin, end or size: a member of a view or of its
    // iterators, an adaptor from `std::views`, or a function such as `std::ranges::empty`. That is not always constant.
    static bool isOfView(FunctionDecl const *fd) {
        auto const *method = dyn_cast<CXXMethodDecl>(fd);
        return isInView(fd) ||
               (isInStd(fd) && accessors.contains(method ? nameOfObject(method->getParent()) : nameOf(fd)));
    }

    // whether `decl` is in a view of the standard library, or in `std::views`
    static bool isInView(Decl const *decl) {
        if (!isInStd(decl))
            return false;
        for (DeclContext const *dc = decl->getLexicalDeclContext(); dc; dc = dc->getParent()) { // also of a friend
            if (auto const *record = dyn_cast<CXXRecordDecl>(dc); record && isView(record))
                return true;
            if (auto const *space = dyn_cast<NamespaceDecl>(dc); space && space->getDeclName().getAsString() == "views")
                return true;
        }
        return false;
    }

    // The function that a view gets to call for its elements, if `fd` makes that view or is an adaptor such as
    // `std::views::filter`, with `arguments` that start with the object. Null if there is none: all other arguments are
    // ranges, sizes and values, which can have a call operator as well, such as `m(row, column)` of a matrix.
    static Expr const *keptFunction(FunctionDecl const *fd, std::vector<Expr const *> const &arguments) {
        auto const *constructor = dyn_cast<CXXConstructorDecl>(fd);
        bool const isMaker =
            constructor ? !constructor->isCopyOrMoveConstructor() : fd->getOverloadedOperator() == OO_Call;
        std::size_t const first = constructor ? 0 : 1;
        if (!isMaker || !isInView(fd) || arguments.size() <= first)
            return nullptr;
        auto const *maker = constructor ? constructor->getParent()
                                        : arguments.front()->IgnoreParenImpCasts()->getType()->getAsCXXRecordDecl();
        std::string name = maker ? nameOfObject(maker) : std::string{};
        std::erase(name, '_'); // `_TakeWhile`, `__take_while::__fn` or `take_while_view`
        if (name.ends_with("view"))
            name.resize(name.size() - 4);
        if (name == "ziptransform")
            return arguments[first];
        return Names{"transform", "filter", "takewhile", "dropwhile", "chunkby", "adjacenttransform"}.contains(name)
                   ? arguments.back()
                   : nullptr;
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

    // Whether every operator that the library can apply to values of these `types` is constant. That is so for the ones
    // that are built in. But for an enum, the user can write one that runs instead, in the namespace of the enum or in
    // the global one. Without an operand of a class, only those that have a parameter of exactly this enum fit. Each of
    // them counts, because which ones the library applies is not known. `op`: if it is known to be this one.
    bool hasConstantOperators(std::vector<QualType> const &types, OverloadedOperatorKind op = OO_None) const {
        std::vector<QualType> operands;
        for (QualType const type : types)
            collectOperands(type, operands);
        if (op != OO_None && !areComparable(operatorsFor(operands)))
            op = OO_None;
        for (std::size_t known = 0; known != operands.size();) { // what an operator returns can be an operand too
            known = operands.size();
            for (auto const *fd : operatorsFor(operands))
                // The library is instantiated here, so all that it calls is marked as used.
                if (fd->isUsed() && (op == OO_None || fd->getOverloadedOperator() == op) &&
                    !(takesAsIs(fd, operands) && isConstantOperator_(fd) && addResult(fd, operands)))
                    return false;
        }
        return true;
    }

    // whether going through this range, or on with this iterator, takes one step per element
    static bool isPlainRange(QualType type) {
        type = withoutReference(type);
        return type->isArrayType() || isIterator(type) || isInserter(type) ||
               (isOneOf(standardClass(type), containers) && hasStandardPolicies(standardClass(type)));
    }

    // How many containers are inside each other in `type`, if it is proven that copying one takes one step per element
    // at each level: 1 for a vector of numbers, 2 for a vector of strings. Otherwise 0. All code that runs has to be
    // from the library, and copying what is at the lowest level has to be constant.
    int copiedLevels(QualType type) const {
        auto const *record = standardClass(type);
        if (!isOneOf(record, copiedByElement) || !isFromLibrary(type))
            return 0;
        // some libraries compare the elements when they copy a tree
        bool const arePoliciesKnown =
            std::ranges::all_of(typeArguments(record) | std::views::drop(record->getName().contains("map") ? 2 : 1),
                                [](QualType argument) {
                                    auto const *policy = standardClass(argument);
                                    return isOneOf(policy, {"allocator"}) ||
                                           (isOneOf(policy, {"char_traits", "less", "greater"}) &&
                                            std::ranges::all_of(typeArguments(policy), isPlain));
                                }) &&
            (!isOneOf(record, trees) ||
             hasConstantOperators(typeArguments(record) | std::views::take(1) | std::ranges::to<std::vector>()));
        QualType const element = elementType(type, ctx_);
        if (!arePoliciesKnown || element.isNull())
            return 0;
        if (isCheapElement(element, false))
            return 1;
        int const levels = copiedLevels(element);
        return levels == 0 ? 0 : levels + 1;
    }

    // whether `type` and all types that it is made with are numbers, pointers or classes of the library, and none is a
    // class or a specialization of the user
    bool isFromLibrary(QualType type) const {
        type = withoutReference(type);
        auto const *record = standardClass(type);
        return type->isScalarType() ||
               (record && ctx_.getSourceManager().isInSystemHeader(record->getLocation()) &&
                std::ranges::all_of(typeArguments(record), [&](QualType argument) { return isFromLibrary(argument); }));
    }

    // whether `type` is a container of the standard library, whatever it compares and allocates with
    static bool isContainer(QualType type) { return isOneOf(standardClass(type), containers); }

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

    // Whether an object of this class that is made from nothing holds nothing: destroying it is constant then.
    static bool isEmptyAtFirst(CXXRecordDecl const *record) {
        return record && isInStd(record) &&
               ((isOneOf(record, containers) && !isOneOf(record, {"array"})) || isOneOf(record, pointers));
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

    // the type that `record` itself declares as `name`, or null
    QualType memberType(CXXRecordDecl const *record, llvm::StringRef name) const {
        for (auto const *member : record->lookup(DeclarationName(&ctx_.Idents.get(name))))
            if (auto const *alias = dyn_cast<TypedefNameDecl>(member))
                return alias->getUnderlyingType();
        return {};
    }

  private:
    ASTContext const &ctx_;
    std::function<bool(FunctionDecl const *)> isConstantOperator_;

    static bool isComparison(FunctionDecl const *fd) {
        auto const op = fd->getOverloadedOperator();
        return op == OO_EqualEqual || op == OO_ExclaimEqual || op == OO_Less || op == OO_Greater ||
               op == OO_LessEqual || op == OO_GreaterEqual || op == OO_Spaceship;
    }

    // the operators of the user in a namespace, by the enums that they have as a parameter
    using Operators = std::map<void const *, std::vector<FunctionDecl const *>>;
    mutable std::map<DeclContext const *, Operators> operators_;

    Operators const &operatorsIn(DeclContext const *space) const {
        auto const [it, isNew] = operators_.try_emplace(space->getPrimaryContext());
        if (!isNew)
            return it->second;
        auto const add = [&](FunctionDecl const *fd) {
            if (isInStd(fd) && isSystem(fd))
                return;
            for (QualType const type : parameterTypes(fd))
                if (auto &known = it->second[withoutReference(type).getAsOpaquePtr()];
                    withoutReference(type)->isEnumeralType() && !std::ranges::contains(known, fd->getCanonicalDecl()))
                    known.push_back(fd->getCanonicalDecl());
        };
        for (int op = OO_Array_Delete + 1; op < NUM_OVERLOADED_OPERATORS; ++op) // all but `new` and `delete`
            for (auto const *found : space->lookup(ctx_.DeclarationNames.getCXXOperatorName(
                     static_cast<OverloadedOperatorKind>(op)))) { // also finds hidden friends
                auto const *function = found->getUnderlyingDecl();
                if (auto const *pattern = dyn_cast<FunctionTemplateDecl>(function))
                    std::ranges::for_each(pattern->specializations(), add);
                else if (auto const *fd = dyn_cast<FunctionDecl>(function))
                    add(fd);
            }
        return it->second;
    }

    // the operators of the user that fit `operands` and have a parameter of an enum in there
    std::vector<FunctionDecl const *> operatorsFor(std::vector<QualType> const &operands) const {
        std::vector<FunctionDecl const *> operators;
        for (QualType const operand : operands) {
            auto const *decl = operand->getAsEnumDecl();
            if (!decl)
                continue;
            DeclContext const *space = decl->getDeclContext()->getEnclosingNamespaceContext();
            while (space->isInlineNamespace())
                space = space->getParent()->getEnclosingNamespaceContext();
            for (DeclContext const *context : std::set<DeclContext const *>{space, ctx_.getTranslationUnitDecl()}) {
                auto const &known = operatorsIn(context);
                if (auto const it = known.find(operand.getAsOpaquePtr()); it != known.end())
                    for (auto const *fd : it->second)
                        if (!std::ranges::contains(operators, fd) &&
                            allParameters(fd, [&](QualType type) { return canTake(type, operands); }))
                            operators.push_back(fd);
            }
        }
        return operators;
    }

    // whether passing operands to the operator `fd` runs no code: a class is not made from something else
    bool takesAsIs(FunctionDecl const *fd, std::vector<QualType> const &operands) const {
        return allParameters(fd, [&](QualType type) {
            return isPlain(type) || (std::ranges::contains(operands, withoutReference(type)) &&
                                     withoutReference(type).isTriviallyCopyableType(ctx_));
        });
    }

    // Whether the library can compare with these operators in the usual way: each can be called, and gives a condition
    // or an ordering. Otherwise `<=>` of a pair uses the `<` of its parts, and `==` can apply `&&` to what it gets.
    static bool areComparable(std::vector<FunctionDecl const *> const &operators) {
        std::set<OverloadedOperatorKind> seen;
        return std::ranges::all_of(operators, [&](FunctionDecl const *fd) {
            QualType const type = withoutReference(fd->getReturnType());
            bool const isUsual =
                fd->getOverloadedOperator() == OO_Spaceship
                    ? isOneOf(standardClass(type), {"strong_ordering", "weak_ordering", "partial_ordering"})
                    : type->isBooleanType();
            bool const isByValue = allParameters(fd, [](QualType parameter) { return !parameter->isReferenceType(); });
            return !isComparison(fd) ||
                   (!fd->isDeleted() && isUsual && isByValue && // or else what is built in fits as well
                    seen.insert(fd->getOverloadedOperator()).second);
        });
    }

    // Whether the library can only do something constant with what the operator `fd` returns, besides applying more
    // operators: it is added to `operands` for those. Not for a condition, which is counted where the library is given
    // operators to combine. A class can be converted, and as a condition it can have operators of its own.
    bool addResult(FunctionDecl const *fd, std::vector<QualType> &operands) const {
        QualType const type = withoutReference(fd->getReturnType());
        auto const add = [&](QualType result) {
            if (!result->isBooleanType())
                collectOperands(result, operands);
            return result->isVoidType() || isPlain(result);
        };
        if (add(type))
            return true;
        auto const *record = type->getAsCXXRecordDecl();
        if (!record || !record->hasDefinition() || isComparison(fd) || !type.isTriviallyCopyableType(ctx_))
            return false;
        if (!std::ranges::contains(operands, type))
            operands.push_back(type);
        return std::ranges::all_of(
            record->getDefinition()->getVisibleConversionFunctions(), [&](NamedDecl const *member) {
                auto const *conversion = dyn_cast<CXXConversionDecl>(member->getUnderlyingDecl());
                return conversion && add(withoutReference(conversion->getConversionType())) &&
                       (!conversion->isUsed() || isConstantOperator_(conversion));
            });
    }

    // Whether the iterators and views that `fd` is a member of or gets go on in constant steps: those of a `iota_view`
    // apply the `++` of what they count.
    bool hasConstantSteps(FunctionDecl const *fd) const {
        std::vector<QualType> types = parameterTypes(fd);
        if (auto const *method = dyn_cast<CXXMethodDecl>(fd))
            types.push_back(ctx_.getCanonicalTagType(method->getParent()));
        std::erase_if(types, [](QualType type) { return !isIterator(type) && !isPlainView(standardClass(type)); });
        return types.empty() || hasConstantOperators(types);
    }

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
               isa<ClassTemplateDecl *>(instance->getSpecializedTemplateOrPartial()) &&
               ctx_.getSourceManager().isInSystemHeader(record->getLocation());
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

    // `name`: what to look it up by; `fd` can be the call operator of an object with that name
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
            return allParameters(fd, isListOfPlain) && hasConstantOperators(parameterTypes(fd));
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
        if (arithmetic.contains(name) || fd->getLiteralIdentifier()) {
            if (fd->getNumParams() == 0 || (name != "exchange" && !hasConstantOperators(parameterTypes(fd))))
                return false;
            return allParameters(fd,
                                 [&](QualType type) {
                                     return isPlain(type) || (compares && isOperatorObject(standardClass(type)));
                                 }) &&
                   !(compares && std::ranges::any_of(fd->parameters(), [](ParmVarDecl const *parameter) {
                         return isFunctionPointer(parameter->getType()); // which is called to compare
                     }));
        }
        // `p != nullptr` only compares pointers, and the type of a bitset says how large it is
        if (fd->isOverloadedOperator())
            return allParameters(fd,
                                 [](QualType type) {
                                     return isPlain(type) || isOneOf(standardClass(type), pointers) ||
                                            isOneOf(standardClass(type), {"bitset"});
                                 }) &&
                   hasConstantParts(fd);
        if (name == "make_exception_ptr") // which copies what it is given
            return allParameters(
                fd, [](QualType type) { return isPlain(type) || isOneOf(standardClass(type), exceptions); });
        // the last one ends the program, like `__assert_fail`
        return name == "current_exception" || name == "uncaught_exceptions" || name == "__glibcxx_assert_fail";
    }

    // Whether the operator `fd` of the library is constant for the parts of its operands: it applies operators to
    // those.
    // `==` only applies `==`, and `<=>` for two values of the same type only `<=>`, if it can. The standard says so.
    bool hasConstantParts(FunctionDecl const *fd) const {
        auto const types = parameterTypes(fd);
        auto const op = fd->getOverloadedOperator();
        if (std::ranges::any_of(types, [](QualType type) { return isOneOf(standardClass(type), {"nullopt_t"}); }))
            return true; // nothing to compare with
        bool const isKnown = op == OO_EqualEqual || (op == OO_Spaceship && isSame(types.front(), types.back()));
        return hasConstantOperators(types, isKnown ? op : OO_None);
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
            return allParameters(method, isPlain) && hasConstantOperators(parameterTypes(method));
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

// The code that the library runs when a member function of an associative container is called: which functions that are
// not from a system header it calls, such as a comparator, a copy constructor, or an operator that a standard
// comparator uses. Clang has instantiated the code of the library for the types in question, so this follows the calls
// in there instead of predicting them from the types. How often the loops of the container itself run is known from
// what the function does, see AssociativeCall; everything else that is not known to be constant is reported. So for
// another version of the library, a new helper makes the result incomplete, unless it is a loop of the container's own
// classes that runs more often than AssociativeCall says.
export class LibraryCode {
  public:
    struct Calls {
        std::vector<FunctionDecl const *> once;    // these are called a constant number of times,
        std::vector<FunctionDecl const *> perStep; // and these for each element that a loop of the container looks at
        // The same for what the container is given to compare or hash keys, if that calls a function that is not known,
        // such as through a pointer: the names of those types in the container.
        std::set<std::string_view> unknownOnce;
        std::set<std::string_view> unknownPerStep;
        bool isKnown = true; // whether all else is constant, besides those loops
    };

    LibraryCode(ASTContext const &ctx, Library const &library) : ctx_(ctx), library_(library) {}

    // `made`: see AssociativeCall
    Calls const &callsOf(CXXMethodDecl const *member, QualType made) {
        auto const [it, isNew] = calls_.try_emplace(member->getCanonicalDecl());
        if (isNew) {
            Walk walk{*this, member->getParent(), made.isNull() ? nullptr : made->getAsCXXRecordDecl()};
            walk.collectOwn(member->getParent());
            walk.call(member, {.isOwn = true});
            it->second = std::move(walk.calls);
        }
        return it->second;
    }

  private:
    // Where code runs. The loops of the container are trusted only as long as all functions around them are its own:
    // an element can be a container too, even one of the same class.
    struct Place {
        bool isOwn = false;
        bool inLoop = false;
        // the name of the type in the container that compares or hashes, if that is running
        std::string_view policy = {};
        bool isUndone = false; // the new element is destroyed, because making it has failed
        auto operator<=>(Place const &) const = default;
    };

    struct Walk {
        LibraryCode const &code;
        CXXRecordDecl const *container;
        CXXRecordDecl const *made;
        Calls calls = {};
        std::set<CXXRecordDecl const *> own = {};                            // the classes that implement the container
        std::map<std::pair<FunctionDecl const *, Place>, bool> visited = {}; // true while the function runs

        void collectOwn(CXXRecordDecl const *record) {
            if (!record || !record->hasDefinition() || !isInStd(record) ||
                !own.insert(record->getCanonicalDecl()).second)
                return;
            for (auto const &base : record->getDefinition()->bases())
                collectOwn(base.getType()->getAsCXXRecordDecl());
            for (auto const *field : record->getDefinition()->fields())
                collectOwn(field->getType()->getAsCXXRecordDecl());
        }

        // Whether `fd`, called by the container's own code, is that too. Making, copying and destroying a container, or
        // calling an object, is something else. `count` of a tree measures the distance between two of its iterators.
        bool isOwn(FunctionDecl const *fd) const {
            auto const *method = dyn_cast<CXXMethodDecl>(fd);
            if (!method)
                return isInStd(fd) && fd->getIdentifier() && Names{"distance", "__distance"}.contains(fd->getName());
            auto const *record = method->getParent();
            while (!own.contains(record->getCanonicalDecl())) { // such as what holds a new node, in a tree
                record = dyn_cast<CXXRecordDecl>(record->getDeclContext());
                if (!record)
                    return false;
            }
            return !isa<CXXConstructorDecl, CXXDestructorDecl>(method) && method->getOverloadedOperator() != OO_Equal &&
                   method->getOverloadedOperator() != OO_Call;
        }

        // the function `fd` is called at `place`
        void call(FunctionDecl const *fd, Place place) {
            for (auto const *parameter : fd->parameters())
                destroy(parameter->getType(), place);
            if (fd->isTrivial() || fd->isConsteval())
                return;
            auto const *method = dyn_cast<CXXMethodDecl>(fd);
            if (method && made && place.policy.empty() &&
                method->getParent()->getCanonicalDecl() == made->getCanonicalDecl() &&
                isDestructorOfMade(method, place))
                return;
            if (fd->isReplaceableGlobalAllocationFunction() && isReplaced(fd->getDeclName(), place))
                return;
            // what the compiler writes for a class of the user only runs the same for its parts
            bool const isGenerated = method && method->isDefaulted() && !method->isUserProvided();
            if (!code.library_.isSystem(fd) && !isGenerated)
                return use(fd, place);
            if ((fd->isNoReturn() && isInStd(fd) && !fd->isTemplateInstantiation()) ||
                isKnown(fd)) // the first: it fails
                return;
            place.isOwn = place.isOwn && isOwn(fd);
            auto const [it, isNew] = visited.try_emplace({fd->getCanonicalDecl(), place}, true);
            if (isNew) {
                body(fd, place);
                visited[{fd->getCanonicalDecl(), place}] = false;
            } else if (it->second && !place.isOwn) { // it calls itself
                calls.isKnown = false;
            }
        }

        // Whether the program has its own `operator new` or `delete`, which then runs at `place`. The one for another
        // set of parameters counts too: those of the library call each other. It can be defined in another file.
        bool isReplaced(DeclarationName name, Place const &place) {
            bool result = false;
            for (auto const *found : code.ctx_.getTranslationUnitDecl()->lookup(name)) {
                auto const *function = dyn_cast<FunctionDecl>(found);
                if (!function || !function->isReplaceableGlobalAllocationFunction())
                    continue;
                FunctionDecl const *own = nullptr;
                for (auto const *declared : function->redecls())
                    if (!declared->isImplicit() && !code.library_.isSystem(declared) &&
                        (!own || declared->isThisDeclarationADefinition()))
                        own = declared;
                if (own && own->isDefined())
                    use(own, place);
                else if (own || function->isDefined()) // in another file, or in the header of another library
                    calls.isKnown = false;
                result = result || own || function->isDefined();
            }
            return result;
        }

        // the function `fd` of the user is called at `place`
        void use(FunctionDecl const *fd, Place const &place) {
            auto &called = place.inLoop ? calls.perStep : calls.once;
            if (!std::ranges::contains(called, fd))
                called.push_back(fd);
        }

        // functions of the library without a body, or for which it does not show that they are constant
        bool isKnown(FunctionDecl const *fd) const {
            if (fd->isReplaceableGlobalAllocationFunction() || fd->isReservedGlobalPlacementOperator())
                return code.library_.isConstant(fd);
            if (!isInStd(fd))
                return false;
            // one step in a tree, on average, and choosing the number of buckets
            static Names const steps{
                "_Rb_tree_increment",           "_Rb_tree_decrement", "_Rb_tree_insert_and_rebalance",
                "_Rb_tree_rebalance_for_erase", "_M_next_bkt",        "_M_need_rehash"};
            if (fd->getIdentifier() && steps.contains(fd->getName()))
                return true;
            // the hash of a number goes through its bytes; only the library can define it
            auto const *method = dyn_cast<CXXMethodDecl>(fd);
            auto const *record = method ? dyn_cast<ClassTemplateSpecializationDecl>(method->getParent()) : nullptr;
            return record && method->getOverloadedOperator() == OO_Call && isOneOf(record, {"hash"}) &&
                   std::ranges::all_of(typeArguments(record), [](QualType type) { return type->isFundamentalType(); });
        }

        // Whether this function is the destructor of the value that is made from nothing, and does not run or is
        // constant for such a value. Since C++11 the value is made in place, and before that it is copied and
        // destroyed.
        bool isDestructorOfMade(CXXMethodDecl const *method, Place const &place) const {
            return isa<CXXDestructorDecl>(method) &&
                   (place.isUndone || (!code.ctx_.getLangOpts().CPlusPlus11 && Library::isEmptyAtFirst(made)));
        }

        void body(FunctionDecl const *fd, Place place) {
            FunctionDecl const *defined = nullptr;
            if (!fd->hasBody(defined) || defined->isDependentContext()) {
                calls.isKnown = false;
                return;
            }
            if (auto const *constructor = dyn_cast<CXXConstructorDecl>(defined))
                for (auto const *init : constructor->inits())
                    run(init->getInit(), place);
            run(defined->getBody(), place);
            if (auto const *destructor = dyn_cast<CXXDestructorDecl>(defined)) {
                auto const *record = destructor->getParent();
                for (auto const *field : record->fields())
                    destroy(field->getType(), place);
                for (auto const &base : record->bases())
                    destroy(base.getType(), place);
                calls.isKnown = calls.isKnown && record->getNumVBases() == 0;
            }
        }

        void destroy(QualType type, Place place) {
            if (type.isDestructedType() == QualType::DK_none)
                return;
            auto const *record = type->getBaseElementTypeUnsafe()->getAsCXXRecordDecl();
            if (auto const *destructor = record && record->hasDefinition() ? record->getDestructor() : nullptr)
                call(destructor, place);
            else
                calls.isKnown = false;
        }

        // The statement or expression `s` runs. Only what is listed here is understood: anything else can run code that
        // is not visible in its parts.
        void run(Stmt const *s, Place place) {
            if (!s)
                return;
            switch (s->getStmtClass()) {
            // not evaluated, or evaluated by the compiler
            case Stmt::UnaryExprOrTypeTraitExprClass:
            case Stmt::CXXNoexceptExprClass:
            case Stmt::TypeTraitExprClass:
            case Stmt::ConceptSpecializationExprClass:
            case Stmt::RequiresExprClass:
            case Stmt::ConstantExprClass:
                return;
            case Stmt::CXXThrowExprClass: // making what is thrown can cost something, and it can be caught
                calls.isKnown = calls.isKnown && !cast<CXXThrowExpr>(s)->getSubExpr();
                return;
            case Stmt::ForStmtClass:
            case Stmt::WhileStmtClass:
            case Stmt::CXXForRangeStmtClass:
                loop(place);
                break;
            case Stmt::DoStmtClass: {
                auto const *condition = cast<DoStmt>(s)->getCond(); // `do { ... } while (false)`, in a macro
                bool again = true;
                if (condition->isValueDependent() || !condition->EvaluateAsBooleanCondition(again, code.ctx_) || again)
                    loop(place);
                break;
            }
            case Stmt::IfStmtClass:
                if (auto const *choice = cast<IfStmt>(s); choice->isConsteval())
                    return run(choice->isNegatedConsteval() ? choice->getThen() : choice->getElse(), place);
                if (auto const *choice = cast<IfStmt>(s); !choice->getInit() && asksForCompiler(choice->getCond()))
                    return run(choice->getElse(), place);
                break;
            case Stmt::DeclStmtClass:
                for (auto const *decl : cast<DeclStmt>(s)->decls())
                    declare(decl, place);
                break;
            case Stmt::CXXCatchStmtClass: // which can copy what it catches
                if (auto const *caught = cast<CXXCatchStmt>(s)->getExceptionDecl();
                    caught && !caught->getType()->isReferenceType())
                    calls.isKnown = false;
                break;
            case Stmt::CXXDefaultArgExprClass:
                return run(cast<CXXDefaultArgExpr>(s)->getExpr(), place);
            case Stmt::CXXDefaultInitExprClass:
                return run(cast<CXXDefaultInitExpr>(s)->getExpr(), place);
            case Stmt::InitListExprClass: // the elements of an array that are not written
                run(cast<InitListExpr>(s)->getArrayFiller(), place);
                break;
            case Stmt::CXXBindTemporaryExprClass:
                call(cast<CXXBindTemporaryExpr>(s)->getTemporary()->getDestructor(), place);
                break;
            case Stmt::CXXConstructExprClass:
            case Stmt::CXXTemporaryObjectExprClass:
                call(cast<CXXConstructExpr>(s)->getConstructor(), place);
                break;
            case Stmt::CXXInheritedCtorInitExprClass:
                call(cast<CXXInheritedCtorInitExpr>(s)->getConstructor(), place);
                break;
            case Stmt::CXXNewExprClass:
                calls.isKnown = calls.isKnown && !cast<CXXNewExpr>(s)->isArray();
                call(cast<CXXNewExpr>(s)->getOperatorNew(), place);
                break;
            case Stmt::CXXDeleteExprClass: {
                auto const *deletion = cast<CXXDeleteExpr>(s);
                auto const *record = deletion->getDestroyedType()->getAsCXXRecordDecl();
                auto const *destructor = record && record->hasDefinition() ? record->getDestructor() : nullptr;
                calls.isKnown = calls.isKnown && !deletion->isArrayForm() && !(destructor && destructor->isVirtual());
                destroy(deletion->getDestroyedType(), place);
                call(deletion->getOperatorDelete(), place);
                break;
            }
            case Stmt::CallExprClass:
            case Stmt::CXXMemberCallExprClass:
            case Stmt::CXXOperatorCallExprClass:
                if (place.isOwn) // also for its arguments, which can be converted
                    place.policy = policyOf(cast<CallExpr>(s));
                called(cast<CallExpr>(s), place);
                break;
            // these only run their parts
            case Stmt::AttributedStmtClass:
            case Stmt::BreakStmtClass:
            case Stmt::CaseStmtClass:
            case Stmt::CompoundStmtClass:
            case Stmt::ContinueStmtClass:
            case Stmt::CXXTryStmtClass:
            case Stmt::DefaultStmtClass:
            case Stmt::NullStmtClass:
            case Stmt::ReturnStmtClass:
            case Stmt::SwitchStmtClass:
            case Stmt::ArrayInitIndexExprClass: // copying an array has a fixed size
            case Stmt::ArrayInitLoopExprClass:
            case Stmt::ArraySubscriptExprClass:
            case Stmt::BinaryOperatorClass:
            case Stmt::CharacterLiteralClass:
            case Stmt::CompoundAssignOperatorClass:
            case Stmt::ConditionalOperatorClass:
            case Stmt::CStyleCastExprClass:
            case Stmt::CXXBoolLiteralExprClass:
            case Stmt::CXXConstCastExprClass:
            case Stmt::CXXFunctionalCastExprClass:
            case Stmt::CXXNullPtrLiteralExprClass:
            case Stmt::CXXPseudoDestructorExprClass:
            case Stmt::CXXReinterpretCastExprClass:
            case Stmt::CXXRewrittenBinaryOperatorClass:
            case Stmt::CXXScalarValueInitExprClass:
            case Stmt::CXXStaticCastExprClass:
            case Stmt::CXXThisExprClass:
            case Stmt::DeclRefExprClass:
            case Stmt::ExprWithCleanupsClass:
            case Stmt::FloatingLiteralClass:
            case Stmt::ImplicitCastExprClass:
            case Stmt::ImplicitValueInitExprClass:
            case Stmt::IntegerLiteralClass:
            case Stmt::LambdaExprClass: // the parts are what it captures
            case Stmt::MaterializeTemporaryExprClass:
            case Stmt::MemberExprClass:
            case Stmt::OpaqueValueExprClass:
            case Stmt::ParenExprClass:
            case Stmt::PredefinedExprClass:
            case Stmt::StringLiteralClass:
            case Stmt::SubstNonTypeTemplateParmExprClass:
            case Stmt::UnaryOperatorClass:
                break;
            default:
                calls.isKnown = false;
            }
            if (auto const *lambda = dyn_cast<LambdaExpr>(s)) {
                for (auto const *captured : lambda->capture_inits())
                    run(captured, place);
                return;
            }
            for (auto const *part : s->children())
                run(part, place);
        }

        // whether `condition` is `std::is_constant_evaluated()`, or a function of the library that only returns that
        static bool asksForCompiler(Expr const *condition) {
            auto const *called = dyn_cast<CallExpr>(condition->IgnoreParenImpCasts());
            auto const *fd = called ? called->getDirectCallee() : nullptr;
            return fd && ((isInStd(fd) && Names{"is_constant_evaluated", "__is_constant_evaluated"}.contains(
                                              fd->getDeclName().getAsString())) ||
                          fd->getBuiltinID() == Builtin::BI__builtin_is_constant_evaluated);
        }

        void loop(Place &place) {
            calls.isKnown = calls.isKnown && place.isOwn;
            place.inLoop = true;
        }

        void declare(Decl const *decl, Place place) {
            if (isa<TypedefNameDecl, UsingDecl, StaticAssertDecl, TagDecl>(decl))
                return;
            auto const *variable = dyn_cast<VarDecl>(decl);
            if (!variable || variable->hasAttr<CleanupAttr>()) {
                calls.isKnown = false;
                return;
            }
            destroy(variable->getType(), place);
            if (auto const *parts = dyn_cast<DecompositionDecl>(variable))
                for (auto const *part : parts->bindings())
                    if (auto const *held = part->getHoldingVar()) { // made by a function `get`
                        run(held->getInit(), place);
                        destroy(held->getType(), place);
                    }
        }

        // the name in the container of the type of the object or pointer that is called, if that compares or hashes
        std::string_view policyOf(CallExpr const *expression) const {
            auto const *op = dyn_cast<CXXOperatorCallExpr>(expression);
            QualType const type =
                (op && op->getOperator() == OO_Call ? op->getArg(0) : expression->getCallee())->getType();
            for (std::string_view const name : {"key_compare", "key_equal", "hasher"})
                if (QualType const policy = code.library_.memberType(container, name);
                    !policy.isNull() && ASTContext::hasSameUnqualifiedType(policy, type))
                    return name;
            return {};
        }

        // Whether `record` is the type of the elements. Those are destroyed with an explicit call, unlike a temporary.
        bool isElement(CXXRecordDecl const *record) const {
            QualType const value = code.library_.memberType(container, "value_type");
            auto const *element = value.isNull() ? nullptr : value->getAsCXXRecordDecl();
            return element && element->getCanonicalDecl() == record->getCanonicalDecl();
        }

        void called(CallExpr const *expression, Place place) {
            if (isa<CXXPseudoDestructorExpr>(expression->getCallee()->IgnoreParens())) // of a number
                return;
            auto const *fd = expression->getDirectCallee();
            auto const *method = dyn_cast_or_null<CXXMethodDecl>(fd);
            if (auto const *destructor = dyn_cast_or_null<CXXDestructorDecl>(fd); destructor && place.policy.empty())
                place.isUndone = place.isUndone || isElement(destructor->getParent());
            if (!fd || (method && method->isVirtual())) {
                if (place.policy.empty())
                    calls.isKnown = false;
                else
                    (place.inLoop ? calls.unknownPerStep : calls.unknownOnce).insert(place.policy);
                return;
            }
            if (fd->getBuiltinID() == 0)
                return call(fd, place);
            if (fd->getBuiltinID() == Builtin::BI__builtin_operator_new ||
                fd->getBuiltinID() == Builtin::BI__builtin_operator_delete) {
                bool const isNew = fd->getBuiltinID() == Builtin::BI__builtin_operator_new;
                isReplaced(code.ctx_.DeclarationNames.getCXXOperatorName(isNew ? OO_New : OO_Delete), place);
                return;
            }
            // The container clears its buckets when it gets more of them, which is constant on average.
            std::vector<Expr const *> const arguments{expression->arg_begin(), expression->arg_end()};
            if (!place.isOwn && !code.library_.isConstant(fd, arguments) &&
                fd->getName() != "__builtin_is_constant_evaluated")
                calls.isKnown = false;
        }
    };

    ASTContext const &ctx_;
    Library const &library_;
    std::map<CXXMethodDecl const *, Calls> calls_;
};

} // namespace csa
