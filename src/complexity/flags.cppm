// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Compiler flags from a compilation database, reduced to those that are safe and that the analysis needs.
//
// A compilation database belongs to the analyzed code, and is found without the user asking for it. The Clang driver
// runs programs and writes files that flags name, also under -fsyntax-only. So this is a list of what is allowed, not
// of what is forbidden: only flags that change how the code is parsed are passed on, and a flag that is not listed here
// (a new one, or one that Clang does not know) is dropped.
module;

#include "clang/Driver/Types.h"
#include "clang/Options/Options.h"
#include "clang/Tooling/ArgumentsAdjusters.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/Option/Arg.h"
#include "llvm/Option/ArgList.h"
#include "llvm/Option/OptTable.h"
#include "llvm/Support/Path.h"
#include "llvm/TargetParser/Triple.h"

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

export module csa.flags;

using namespace clang;

namespace csa {

namespace {

// Clang's own option table is used, so that spellings, aliases and separate values are read as the driver reads them.
// The result points into `flags`. A last flag without its value is not in the result, but in `incomplete`.
llvm::opt::InputArgList parse(std::vector<std::string> const &flags, std::string *incomplete = nullptr) {
    std::vector<char const *> argv;
    argv.reserve(flags.size());
    for (auto const &flag : flags)
        argv.push_back(flag.c_str());
    unsigned missingIndex = 0;
    unsigned missingCount = 0;
    auto args =
        getDriverOptTable().ParseArgs(argv, missingIndex, missingCount, llvm::opt::Visibility(options::ClangOption));
    if (missingCount != 0 && incomplete)
        *incomplete = flags[missingIndex];
    return args;
}
llvm::opt::InputArgList parse(std::vector<std::string> &&flags) = delete;

// Whether `target`, a triple or an architecture, is only that. The driver reads the configuration file `<target>.cfg`,
// so a directory in it makes the driver read flags from the analyzed code. For a GPU, the driver runs a program to
// detect it.
bool isAllowedTarget(llvm::StringRef target) {
    if (!llvm::all_of(target, [](char c) { return llvm::isAlnum(c) || c == '-' || c == '_' || c == '.'; }))
        return false;
    llvm::Triple const triple(llvm::Triple::normalize(target)); // like the driver: the parts can be in any order
    return !triple.isGPU() && !triple.isSPIROrSPIRV();
}

// whether the name of `file` makes the driver compile it for a GPU
bool isGpuSource(llvm::StringRef file) {
    auto const type = driver::types::lookupTypeForExtension(llvm::sys::path::extension(file).ltrim('.'));
    return driver::types::isCuda(type) || driver::types::isHIP(type);
}

bool isAllowed(llvm::opt::Arg const &arg, llvm::StringRef file) {
    using namespace options;
    auto const &option = arg.getOption();

    // flags of which only some values are allowed
    switch (option.getID()) {
    case OPT_x: // no offloading languages such as cuda and hip
        return llvm::is_contained({"c", "c-header", "c++", "c++-header", "c++-module"},
                                  llvm::StringRef(arg.getValue()));
    case OPT_target:
    case OPT_arch:
    case OPT_gcc_triple_EQ:
        return isAllowedTarget(arg.getValue());
    case OPT_march_EQ: // the driver runs a program to detect a native GPU
    case OPT_mcpu_EQ:
        return llvm::StringRef(arg.getValue()) != "native" || !isGpuSource(file);
    case OPT_fsanitize_EQ: // those that code can test for; others need flags that are not on the list
        return llvm::all_of(arg.getValues(), [](llvm::StringRef name) {
            return llvm::is_contained({"address", "hwaddress", "leak", "memory", "thread", "undefined"}, name);
        });
    case OPT_driver_mode: // not the flags of cl.exe
        return llvm::is_contained({"gcc", "g++"}, llvm::StringRef(arg.getValue()));
    default:
        break;
    }

    static constexpr auto allowed = std::to_array<unsigned>({
        // include paths and files
        OPT_I,
        OPT_isystem,
        OPT_iquote,
        OPT_idirafter,
        OPT_isystem_after,
        OPT_cxx_isystem,
        OPT_stdlibxx_isystem,
        OPT_iprefix,
        OPT_iwithprefix,
        OPT_iwithprefixbefore,
        OPT_F,
        OPT_iframework,
        OPT_imacros,
        OPT_embed_dir_EQ,
        OPT_working_directory,
        OPT_nostdinc,
        OPT_nostdincxx,
        OPT_nostdlibinc,
        OPT_nobuiltininc,
        // which standard library and system headers
        OPT__sysroot_EQ,
        OPT_isysroot,
        OPT_stdlib_EQ,
        OPT_gcc_toolchain,
        OPT_gcc_install_dir_EQ,
        OPT_fexperimental_library,
        // macros
        OPT_D,
        OPT_U,
        OPT_undef,
        // language
        OPT_std_EQ,
        OPT_ansi,
        OPT_ftrigraphs,
        OPT_fno_trigraphs,
        OPT_fexceptions,
        OPT_fno_exceptions,
        OPT_faccess_control,
        OPT_fno_access_control,
        OPT_fno_sanitize_EQ,
        OPT_fcxx_exceptions,
        OPT_fno_cxx_exceptions,
        OPT_frtti,
        OPT_fno_rtti,
        OPT_fchar8__t,
        OPT_fno_char8__t,
        OPT_fsigned_char,
        OPT_fno_signed_char,
        OPT_funsigned_char,
        OPT_fno_unsigned_char,
        OPT_fshort_wchar,
        OPT_fno_short_wchar,
        OPT_fshort_enums,
        OPT_fno_short_enums,
        OPT_fms_extensions,
        OPT_fno_ms_extensions,
        OPT_fms_compatibility,
        OPT_fno_ms_compatibility,
        OPT_fms_compatibility_version,
        OPT_fgnuc_version_EQ,
        OPT_fdelayed_template_parsing,
        OPT_fno_delayed_template_parsing,
        OPT_fgnu_keywords,
        OPT_fno_gnu_keywords,
        OPT_fasm,
        OPT_fno_asm,
        OPT_fdeclspec,
        OPT_fno_declspec,
        OPT_foperator_names,
        OPT_fno_operator_names,
        OPT_fdollars_in_identifiers,
        OPT_fno_dollars_in_identifiers,
        OPT_fblocks,
        OPT_fno_blocks,
        OPT_fcoroutines,
        OPT_fno_coroutines,
        OPT_freflection,
        OPT_fsized_deallocation,
        OPT_fno_sized_deallocation,
        OPT_faligned_allocation,
        OPT_fno_aligned_allocation,
        OPT_fnew_alignment_EQ,
        OPT_fthreadsafe_statics,
        OPT_fno_threadsafe_statics,
        OPT_fstrict_flex_arrays_EQ,
        OPT_ffreestanding,
        OPT_fhosted,
        OPT_fbuiltin,
        OPT_fno_builtin,
        OPT_fno_builtin_,
        OPT_ftemplate_depth_EQ,
        OPT_fconstexpr_depth_EQ,
        OPT_fconstexpr_steps_EQ,
        OPT_fbracket_depth_EQ,
        // flags that define macros, on which headers depend (`__AVX2__`, `__OPTIMIZE__`, `_OPENMP`, `__PIC__`, ...)
        OPT_O_Group,
        OPT_m_x86_Features_Group,
        OPT_m_arm_Features_Group,
        OPT_m_aarch64_Features_Group,
        OPT_m32,
        OPT_m64,
        OPT_mabi_EQ,
        OPT_mfpu_EQ,
        OPT_mfloat_abi_EQ,
        OPT_mthumb,
        OPT_mno_thumb,
        OPT_fopenmp,
        OPT_fopenmp_EQ,
        OPT_fno_openmp,
        OPT_fopenmp_version_EQ,
        OPT_fopenmp_simd,
        OPT_fno_openmp_simd,
        OPT_pthread,
        OPT_fPIC,
        OPT_fno_PIC,
        OPT_fpic,
        OPT_fno_pic,
        OPT_fPIE,
        OPT_fno_PIE,
        OPT_fpie,
        OPT_fno_pie,
        OPT_ffast_math,
        OPT_fno_fast_math,
        OPT_ffinite_math_only,
        OPT_fno_finite_math_only,
        // which diagnostics are shown
        OPT_W_Joined,
        OPT_Wall,
        OPT_pedantic,
        OPT_pedantic_errors,
        OPT_w,
    });
    return std::ranges::any_of(allowed, [&](unsigned id) { return option.matches(id); });
}

// Flags that cannot change the analysis, so dropping them is no news. A message about them on every run would teach the
// user to ignore it.
bool isIrrelevant(llvm::opt::Arg const &arg) {
    using namespace options;
    static constexpr auto irrelevant = std::to_array<unsigned>({
        // what to do with the result of compiling: replaced by the analysis
        OPT_c,
        OPT_o,
        OPT_fsyntax_only,
        OPT_resource_dir,
        // debug information, code generation and linking
        OPT_DebugInfo_Group,
        OPT_flto_EQ,
        OPT_fno_lto,
        OPT_fvisibility_EQ,
        OPT_fvisibility_inlines_hidden,
        OPT_ffunction_sections,
        OPT_fdata_sections,
        OPT_fomit_frame_pointer,
        OPT_fno_omit_frame_pointer,
        OPT_fno_plt,
        OPT_fno_semantic_interposition,
        OPT_fstack_clash_protection,
        OPT_mtune_EQ,
        OPT_pipe,
        OPT_L,
        OPT_l,
        OPT_Wl_COMMA,
        // the layout of diagnostics
        OPT_fcolor_diagnostics,
        OPT_fno_color_diagnostics,
        OPT_fdiagnostics_color_EQ,
    });
    return std::ranges::any_of(irrelevant, [&](unsigned id) { return arg.getOption().matches(id); });
}

// An alias can turn into another flag when it is written out: `--warn-=p,-MD,x` becomes `-Wp,-MD,x`, and an empty
// value makes a flag take the next one as its value. Such a flag does not read back as itself.
bool readsBackAs(std::vector<std::string> const &flags, llvm::opt::Arg const &expected) {
    if (llvm::is_contained(flags, "--")) // the end of the flags, to the adjusters that run later
        return false;
    auto const args = parse(flags);
    if (args.size() != 1)
        return false;
    auto const &arg = **args.begin();
    return arg.getOption().getID() == expected.getOption().getID() &&
           std::ranges::equal(arg.getValues(), expected.getValues(),
                              [](llvm::StringRef a, llvm::StringRef b) { return a == b; });
}

} // namespace

// `commandLine`, which compiles `file`, without the flags that are not allowed. Those are added to `dropped`. Only
// `commandLine[0]`, the compiler, is replaced by `compiler`: Clang reads a configuration file and looks for programs
// next to it.
export tooling::CommandLineArguments allowedFlags(tooling::CommandLineArguments const &commandLine, std::string file,
                                                  std::string const &compiler, std::vector<std::string> &dropped) {
    tooling::CommandLineArguments result{compiler};

    // Straight to the compiler, because the driver would load a precompiled `<header>.pch` instead if there is one:
    // a binary file that Clang trusts.
    auto const include = [&](std::string const &header) {
        result.insert(result.end(), {"-Xclang", "-include", "-Xclang", header});
    };
    auto const isHeader = [](llvm::StringRef name) { return !name.empty() && !name.starts_with("-"); };

    std::vector<std::string> const flags(commandLine.begin() + (commandLine.empty() ? 0 : 1), commandLine.end());
    std::string incomplete;
    auto const args = parse(flags, &incomplete);
    bool hasArch = false;
    for (auto it = args.begin(); it != args.end(); ++it) {
        auto const &arg = **it;
        auto const &option = arg.getOption();
        if (option.matches(options::OPT_include) && isHeader(arg.getValue())) {
            include(arg.getValue());
            continue;
        }
        // CMake writes the header it precompiled as `-Xclang -include -Xclang <header>`
        if (auto const next = std::next(it);
            option.matches(options::OPT_Xclang) && llvm::StringRef(arg.getValue()) == "-include" &&
            next != args.end() && (*next)->getOption().matches(options::OPT_Xclang) && isHeader((*next)->getValue())) {
            include((*next)->getValue());
            it = next;
            continue;
        }
        // The file itself, added below. A command that Clang derives from that of another file has it after a `--`.
        if ((option.getKind() == llvm::opt::Option::InputClass || option.matches(options::OPT__DASH_DASH)) &&
            arg.getNumValues() == 1 && llvm::sys::path::filename(arg.getValue()) == llvm::sys::path::filename(file))
            continue;
        // a universal binary has several, but the file can only be parsed for one
        if (option.matches(options::OPT_arch) && std::exchange(hasArch, true)) {
            dropped.push_back(arg.getAsString(args));
            continue;
        }
        if (isAllowed(arg, file)) {
            llvm::opt::ArgStringList rendered;
            arg.render(args, rendered);
            if (std::vector<std::string> const kept(rendered.begin(), rendered.end()); readsBackAs(kept, arg)) {
                result.insert(result.end(), kept.begin(), kept.end());
                continue;
            }
        }
        if (!isIrrelevant(arg))
            dropped.push_back(arg.getAsString(args));
    }

    if (!incomplete.empty())
        dropped.push_back(std::move(incomplete));

    result.insert(result.end(), {"--", std::move(file)});
    return result;
}

// whether the name of `file` tells Clang its language: it reads `.h` as C, and does not know other extensions
bool tellsLanguage(llvm::StringRef file) {
    auto const type = driver::types::lookupTypeForExtension(llvm::sys::path::extension(file).ltrim('.'));
    return type != driver::types::TY_CHeader && type != driver::types::TY_INVALID;
}

// `commandLine`, which Clang derived from `original`, the command of the similar file `similar`, without a language
// that is only Clang's guess from the name of that file: it writes `-x c-header` if that is a `.h` file.
export tooling::CommandLineArguments withoutGuessedLanguage(tooling::CommandLineArguments commandLine,
                                                            llvm::StringRef similar,
                                                            tooling::CommandLineArguments const &original) {
    if (tellsLanguage(similar) || parse(original).hasArg(options::OPT_x))
        return commandLine;
    std::vector<std::string> const guess{"-x", "c-header"};
    if (auto const found = std::ranges::find_end(commandLine, guess); !found.empty())
        commandLine.erase(found.begin(), found.end());
    return commandLine;
}

// `commandLine`, with C++ as the language of `file` if its name does not tell. A `-x` that is already in `commandLine`
// comes later, so it wins. This is not done with
// `--driver-mode`, which also applies to C files and is part of the name of the configuration file that Clang reads.
export tooling::CommandLineArguments preferCxx(tooling::CommandLineArguments commandLine, llvm::StringRef file) {
    if (commandLine.empty() || tellsLanguage(file))
        return commandLine;
    if (llvm::is_contained(commandLine, "--driver-mode=cl")) // only with trusted flags
        commandLine.insert(commandLine.begin() + 1, "/TP");
    else
        commandLine.insert(commandLine.begin() + 1, {"-x", "c++-header"});
    return commandLine;
}

} // namespace csa
