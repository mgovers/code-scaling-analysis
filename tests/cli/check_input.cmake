# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# Regression test for untrusted input. A compilation database must not make csa-complexity run a program or write a
# file, unless the user asks for it, and the exit status must tell whether every file was analyzed. The program is
# harmless: it creates a marker file in WORK_DIR.
# Invoked as `cmake -DCSA=<tool> -DWORK_DIR=<directory in the build tree> -P check_input.cmake`.

if(NOT CSA OR NOT WORK_DIR)
    message(
        FATAL_ERROR
        "usage: cmake -DCSA=<csa-complexity> -DWORK_DIR=<directory> -P check_input.cmake"
    )
endif()

set(MARKER "${WORK_DIR}/marker")
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

include("${CMAKE_CURRENT_LIST_DIR}/helpers.cmake")

function(write_tool path)
    file(WRITE "${path}" "#!/bin/sh\necho ran > '${MARKER}'\n")
    file(CHMOD "${path}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
endfunction()

# --- flags that run a program
set(run_tool
    -fopenmp
    --offload-arch=native
    --offload-arch-tool=${WORK_DIR}/tool.sh
    -nogpulib
)
write_tool("${WORK_DIR}/tool.sh")

list(JOIN run_tool "\n" lines)
file(WRITE "${WORK_DIR}/flags/a.cpp" "void f() {}\n")
file(WRITE "${WORK_DIR}/flags/compile_flags.txt" "${lines}\n")

list(JOIN run_tool "\", \"" arguments)
file(WRITE "${WORK_DIR}/commands/a.cpp" "void f() {}\n")
file(
    WRITE "${WORK_DIR}/commands/compile_commands.json"
    "[{\"directory\": \"${WORK_DIR}/commands\", \"file\": \"a.cpp\",
       \"arguments\": [\"clang++\", \"${arguments}\", \"-c\", \"a.cpp\"]}]\n"
)

foreach(database IN ITEMS flags commands)
    run(0 ${database}/a.cpp)
    if(EXISTS "${MARKER}")
        message(FATAL_ERROR "${database}: a compiler flag ran a program")
    endif()
    expect("${out}" "a.cpp:1: f")
    expect("${err}" "--offload-arch-tool=${WORK_DIR}/tool.sh")

    # the flags do run it when they are trusted: otherwise the check above proves nothing
    run(0 --trust-compile-flags ${database}/a.cpp)
    if(NOT EXISTS "${MARKER}")
        message(FATAL_ERROR "${database}: --trust-compile-flags has no effect")
    endif()
    file(REMOVE "${MARKER}")
endforeach()

# flags after `--` are the user's own: all of them are passed on. This one is not on the list, and affects parsing.
file(WRITE "${WORK_DIR}/typed.cpp" "#ifdef TYPED\nvoid typed() {}\n#endif\n")
run(0 typed.cpp -- -Xclang -DTYPED)
expect("${out}" "typed.cpp:2: typed")

# Flags after `--` that compile nothing make Clang search for a database instead: it must not get their trust.
foreach(
    typed
    IN
    ITEMS
        "-x;nonsense"
        "-E"
        "-M"
        "-MM"
        "--help"
        "--version"
        "-dumpversion"
        "-print-search-dirs"
)
    foreach(database IN ITEMS flags commands)
        run(2 ${database}/a.cpp -- ${typed})
        if(EXISTS "${MARKER}")
            message(FATAL_ERROR "-- ${typed}: ${database} was trusted")
        endif()
        expect("${err}" "the compiler flags after -- do not compile a file")
    endforeach()
endforeach()

# --- a configuration file next to the compiler that the database names
file(WRITE "${WORK_DIR}/config/a.cpp" "void f() {}\n")
file(WRITE "${WORK_DIR}/config/bin/clang.cfg" "${lines}\n")
file(WRITE "${WORK_DIR}/config/bin/clang++.cfg" "${lines}\n")
file(
    WRITE "${WORK_DIR}/config/compile_commands.json"
    "[{\"directory\": \"${WORK_DIR}/config\", \"file\": \"a.cpp\",
       \"arguments\": [\"${WORK_DIR}/config/bin/clang++\", \"-c\", \"a.cpp\"]}]\n"
)
run(0 config/a.cpp)
if(EXISTS "${MARKER}")
    message(FATAL_ERROR "a configuration file ran a program")
endif()
run(0 --trust-compile-flags config/a.cpp)
if(NOT EXISTS "${MARKER}")
    message(
        FATAL_ERROR
        "the configuration file is not read, so this test proves nothing"
    )
endif()
file(REMOVE "${MARKER}")

# --- a configuration file in the analyzed code, found through the name of the target
foreach(
    name
    IN
    ITEMS "x86_64-a/evil-linux-gnu" "./evil" "${WORK_DIR}/target/evil"
)
    file(REMOVE_RECURSE "${WORK_DIR}/target")
    file(WRITE "${WORK_DIR}/target/a.cpp" "void f() {}\n")
    cmake_path(
        ABSOLUTE_PATH name
        BASE_DIRECTORY "${WORK_DIR}/target"
        OUTPUT_VARIABLE path
    )
    # the driver writes a triple of three parts in full: x86_64-a/evil-linux-gnu stays as it is
    foreach(
        suffix
        IN
        ITEMS ".cfg" "-clang.cfg" "-clang++.cfg" "-unknown-unknown.cfg"
    )
        file(WRITE "${path}${suffix}" "${lines}\n")
    endforeach()
    foreach(flag IN ITEMS "--target=${name}" "-target\n${name}")
        file(WRITE "${WORK_DIR}/target/compile_flags.txt" "${flag}\n")
        run(0 target/a.cpp)
        if(EXISTS "${MARKER}")
            message(FATAL_ERROR "${flag}: a configuration file ran a program")
        endif()
        expect("${err}" "${name}")

        execute_process(
            COMMAND "${CSA}" --trust-compile-flags target/a.cpp
            WORKING_DIRECTORY "${WORK_DIR}"
            TIMEOUT ${RUN_TIMEOUT}
            RESULT_VARIABLE rc
            OUTPUT_QUIET
            ERROR_QUIET
        )
        # Clang does not know every such target, so the status can be 0 or 1. A crash or time-out is a text.
        if(NOT rc MATCHES "^[01]$")
            message(FATAL_ERROR "${flag}: exit status ${rc}")
        endif()
        if(NOT EXISTS "${MARKER}")
            message(FATAL_ERROR "${flag}: not read, so this proves nothing")
        endif()
        file(REMOVE "${MARKER}")
    endforeach()
endforeach()

# --- flags that overwrite a file
set(precious "${WORK_DIR}/precious")
file(WRITE "${WORK_DIR}/write/a.cpp" "void f() {}\n")
foreach(
    flags
    IN
    ITEMS
        "--serialize-diagnostics\n${precious}"
        "-Wp,-MD,${precious}"
        "-Xclang\n-dependency-file\n-Xclang\n${precious}\n-Xclang\n-MT\n-Xclang\nx"
)
    file(WRITE "${WORK_DIR}/write/compile_flags.txt" "${flags}\n")
    file(WRITE "${precious}" "precious")
    run(0 write/a.cpp)
    file(READ "${precious}" content)
    if(NOT content STREQUAL "precious")
        message(FATAL_ERROR "overwrote a file: ${flags}")
    endif()

    run(0 --trust-compile-flags write/a.cpp)
    file(READ "${precious}" content)
    if(content STREQUAL "precious")
        message(FATAL_ERROR "does not write, so proves nothing: ${flags}")
    endif()
endforeach()

# --- what parsing needs is kept, also when the value is a separate argument, and flags of GCC do no harm
file(WRITE "${WORK_DIR}/keep/sys/header.hpp" "#define HEADER 1\n")
file(WRITE "${WORK_DIR}/keep/forced.hpp" "#define FORCED 1\n")
file(
    WRITE "${WORK_DIR}/keep/a.cpp"
    "#include <header.hpp>
#if HEADER && FORCED && MACRO && __cplusplus > 202002L
void all_flags() {}
#endif
"
)
file(
    WRITE "${WORK_DIR}/keep/compile_flags.txt"
    "-isystem\nsys\n-include\nforced.hpp\n-D\nMACRO=1\n-std=c++23\n-fgcc-only-flag\n"
)
run(0 keep/a.cpp)
expect("${out}" "all_flags")
expect("${err}" "(--trust-compile-flags passes them on): -fgcc-only-flag\n")

# --- a C file is parsed as C, also when the compiler of the database is not used
file(WRITE "${WORK_DIR}/c/a.c" "void c(int class) {}\n")
file(WRITE "${WORK_DIR}/c/b.cpp" "template <class T> void cpp(T) {}\n")
file(
    WRITE "${WORK_DIR}/c/compile_commands.json"
    "[{\"directory\": \"${WORK_DIR}/c\", \"file\": \"a.c\",
       \"arguments\": [\"cc\", \"-std=gnu11\", \"-c\", \"a.c\"]},
      {\"directory\": \"${WORK_DIR}/c\", \"file\": \"b.cpp\",
       \"arguments\": [\"c++\", \"-std=c++23\", \"-c\", \"b.cpp\"]}]\n"
)
run(0 c/a.c c/b.cpp)
expect("${out}" "a.c:1: c\n")
expect("${out}" "b.cpp:1: cpp\n")
if(err MATCHES "error|warning|ignored")
    message(FATAL_ERROR "C and C++ files: unexpected messages:\n${err}")
endif()

# --- a header named .h is parsed as C++, whatever the flags come from
set(cxx_header
    "#include <vector>\ntemplate <class T> int size(std::vector<T> const &v) { int n = 0; for (T x : v) n += x; return n; }\n"
)
set(c_header "static inline int c(int class) { return class; }\n")

# runs on a header, with extra arguments, and expects no message and `part` in the result
function(run_header header part)
    run(0 ${header} ${ARGN})
    expect("${out}" "${part}")
    if(err MATCHES "error|warning|ignored")
        message(FATAL_ERROR "${header};${ARGN}: unexpected messages:\n${err}")
    endif()
endfunction()

file(WRITE "${WORK_DIR}/h/fixed/box.h" "${cxx_header}")
file(WRITE "${WORK_DIR}/h/fixed/box.inl" "${cxx_header}")
file(WRITE "${WORK_DIR}/h/fixed/compile_flags.txt" "-std=c++23\n")
file(WRITE "${WORK_DIR}/h/json/box.h" "${cxx_header}")
file(WRITE "${WORK_DIR}/h/json/similar.h" "${cxx_header}")
file(WRITE "${WORK_DIR}/h/json/other.cpp" "void other() {}\n")
file(
    WRITE "${WORK_DIR}/h/json/compile_commands.json"
    "[{\"directory\": \"${WORK_DIR}/h/json\", \"file\": \"box.h\",
       \"arguments\": [\"mpicxx\", \"-std=c++23\", \"-c\", \"box.h\"]},
      {\"directory\": \"${WORK_DIR}/h/json\", \"file\": \"other.cpp\",
       \"arguments\": [\"mpicxx\", \"-std=c++23\", \"-c\", \"other.cpp\"]}]\n"
)
foreach(trust IN ITEMS "" "--trust-compile-flags")
    foreach(header IN ITEMS fixed/box.h fixed/box.inl json/box.h json/similar.h)
        run_header(h/${header} "O(count(v))" ${trust})
    endforeach()
endforeach()
run_header(h/fixed/box.h "O(count(v))" -- -std=c++23)
run_header(h/fixed/box.h "O(count(v))" --)

# Without a database: Clang also searches the directories above the given one, so only the root has none.
run(0 -p / h/fixed/box.h)
expect("${out}" "O(count(v))")
expect("${err}" "Running without flags")

# an explicit language wins
file(WRITE "${WORK_DIR}/h/c/c.h" "${c_header}")
file(WRITE "${WORK_DIR}/h/c/compile_flags.txt" "-x\nc\n")
file(WRITE "${WORK_DIR}/h/cxx/a.c" "template <class T> void cxx(T) {}\n")
file(WRITE "${WORK_DIR}/h/cxx/compile_flags.txt" "-x\nc++\n")
file(WRITE "${WORK_DIR}/h/cjson/c.h" "${c_header}")
file(WRITE "${WORK_DIR}/h/cjson/similar.h" "${c_header}")
file(
    WRITE "${WORK_DIR}/h/cjson/compile_commands.json"
    "[{\"directory\": \"${WORK_DIR}/h/cjson\", \"file\": \"c.h\",
       \"arguments\": [\"cc\", \"-x\", \"c\", \"-c\", \"c.h\"]}]\n"
)
foreach(trust IN ITEMS "" "--trust-compile-flags")
    run_header(h/cjson/c.h ": c\n" ${trust})
    run_header(h/cjson/similar.h ": c\n" ${trust})
    run_header(h/c/c.h ": c\n" ${trust})
    run_header(h/cxx/a.c ": cxx\n" ${trust})
endforeach()
run_header(h/fixed/box.h "O(count(v))" -- -x c++)
run_header(h/c/c.h ": c\n" -- -x c)
run_header(c/a.c ": c\n" --)

# the filter still applies to a header
file(WRITE "${WORK_DIR}/flags/a.h" "void f() {}\n")
file(WRITE "${WORK_DIR}/config/a.h" "void f() {}\n")
foreach(header IN ITEMS flags/a.h config/a.h)
    run(0 ${header})
    if(EXISTS "${MARKER}")
        message(FATAL_ERROR "${header}: ran a program")
    endif()
endforeach()

# --- a file that is not in the database gets the flags of a similar one, without a message
file(WRITE "${WORK_DIR}/c/other.hpp" "void header() {}\n")
run(0 c/other.hpp)
expect("${out}" "header")
if(NOT err STREQUAL "")
    message(FATAL_ERROR "a file that is not in the database:\n${err}")
endif()

# --- names from the database cannot control the terminal, and are printed once
string(ASCII 27 escape)
file(WRITE "${WORK_DIR}/escape/a.cpp" "void f() {}\n")
file(WRITE "${WORK_DIR}/escape/compile_flags.txt" "-${escape}x\n-${escape}x\n")
run(0 escape/a.cpp)
expect("${err}" "passes them on): -\\033x\n")
run(1 "escape/${escape}.cpp")
expect("${err}" "not analyzed: escape/\\033.cpp")

# nor can the name of a file in the results, which is also in the name of a lambda; other characters stay readable
string(ASCII 194 155 control) # U+009B in UTF-8, which some terminals take for the start of a command
file(
    WRITE "${WORK_DIR}/escape/ö${escape}c${control}.cpp"
    "template <class F> void call(F f) { f(); }\nvoid größe() { call([] {}); }\n"
)
run(0 "escape/ö${escape}c${control}.cpp" --)
expect("${out}" "/ö\\033c\\302\\233.cpp:2: größe\n")
expect("${out}" "call<(lambda at ö\\033c\\302\\233.cpp:2:")
if(out MATCHES "${escape}|${control}")
    message(FATAL_ERROR "a control character in the text output:\n${out}")
endif()

# the JSON output can end up in a terminal too; it still means the same name
string(ASCII 127 delete)
set(name "ö${escape}c${control}d${delete}.cpp")
file(WRITE "${WORK_DIR}/escape/${name}" "void größe() {}\n")
run(0 --json "escape/${name}" --)
expect("${out}" "/ö\\u001bc\\u009bd\\u007f.cpp\"")
expect("${out}" "\"größe\"")
if(out MATCHES "${escape}|${control}|${delete}")
    message(FATAL_ERROR "a control character in the JSON output:\n${out}")
endif()
string(JSON file GET "${out}" 0 file)
expect("${file}" "/${name}")

# JSON has to be UTF-8, also if the name of a file is not. Some file systems, as on macOS, refuse such a name.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    string(ASCII 255 invalid)
    string(ASCII 239 191 189 replacement) # U+FFFD
    file(WRITE "${WORK_DIR}/escape/ö${invalid}.cpp" "void f() {}\n")
    run(0 --json "escape/ö${invalid}.cpp" --)
    expect("${out}" "/ö${replacement}.cpp\"")
endif()

# --- exit status
file(WRITE "${WORK_DIR}/good.cpp" "void good() {}\n")
file(
    WRITE "${WORK_DIR}/errors.cpp"
    "#include \"missing.hpp\"\nvoid errors() { undeclared(); }\n"
)
run(0 good.cpp --)
run(0 --hide-diagnostics errors.cpp --) # compile errors, but analyzed
expect("${out}" "errors")
run(1 --hide-diagnostics missing.cpp good.cpp --)
expect("${out}" "good") # the other files are still reported
expect("${err}" "not analyzed: missing.cpp")
run(1 --hide-diagnostics good.cpp -- --target=nonsense)
expect("${err}" "not analyzed: good.cpp")
run(2 --bound=nonsense good.cpp --)
run(2 --bound=n=m^4294967296 good.cpp --)
expect(
    "${err}"
    "--bound: a degree above 32 or more than 256 terms at position 2"
)
run(2 --no-such-option good.cpp --)

# a file without functions has no results, but the output is still complete
file(WRITE "${WORK_DIR}/nothing.cpp" "int nothing;\n")
run(0 nothing.cpp --)
if(NOT "${out}${err}" STREQUAL "")
    message(FATAL_ERROR "text without results:\n${out}${err}")
endif()
run(0 --json nothing.cpp --)
if(NOT out STREQUAL "[\n]\n")
    message(FATAL_ERROR "JSON without results:\n${out}")
endif()

# results that cannot be written, both when the output fits in a buffer and when it does not
if(EXISTS /dev/full)
    set(many "")
    foreach(i RANGE 500)
        string(APPEND many "void f${i}() {}\n")
    endforeach()
    file(WRITE "${WORK_DIR}/many.cpp" "${many}")
    foreach(
        arguments
        IN
        ITEMS
            "good.cpp"
            "many.cpp"
            "--json;nothing.cpp"
            "--json;good.cpp"
            "--json;many.cpp"
    )
        execute_process(
            COMMAND "${CSA}" ${arguments} --
            WORKING_DIRECTORY "${WORK_DIR}"
            TIMEOUT ${RUN_TIMEOUT}
            RESULT_VARIABLE rc
            OUTPUT_FILE /dev/full
            ERROR_VARIABLE err
        )
        if(NOT rc STREQUAL "1")
            message(FATAL_ERROR "${arguments}: full disk, status ${rc}: ${err}")
        endif()
        expect("${err}" "csa-complexity: ")
    endforeach()
endif()

# a directory that does not exist, as in an outdated database, does not end the run
file(WRITE "${WORK_DIR}/stale/a.cpp" "void stale() {}\n")
file(WRITE "${WORK_DIR}/stale/b.cpp" "void fresh() {}\n")
file(
    WRITE "${WORK_DIR}/stale/compile_commands.json"
    "[{\"directory\": \"${WORK_DIR}/gone\", \"file\": \"${WORK_DIR}/stale/a.cpp\",
       \"arguments\": [\"c++\", \"-c\", \"${WORK_DIR}/stale/a.cpp\"]},
      {\"directory\": \"${WORK_DIR}/stale\", \"file\": \"b.cpp\",
       \"arguments\": [\"c++\", \"-c\", \"b.cpp\"]}]\n"
)
run(1 stale/a.cpp stale/b.cpp)
expect("${out}" "fresh")
expect("${err}" "not analyzed: stale/a.cpp")

# a file with several commands is only analyzed if all of them work
file(WRITE "${WORK_DIR}/several/a.cpp" "void several() {}\n")
file(
    WRITE "${WORK_DIR}/several/compile_commands.json"
    "[{\"directory\": \"${WORK_DIR}/several\", \"file\": \"a.cpp\",
       \"arguments\": [\"c++\", \"-c\", \"a.cpp\"]},
      {\"directory\": \"${WORK_DIR}/several\", \"file\": \"a.cpp\",
       \"arguments\": [\"c++\", \"--target=nonsense\", \"-c\", \"a.cpp\"]}]\n"
)
run(1 --hide-diagnostics several/a.cpp)
expect("${out}" "several")
expect("${err}" "not analyzed: several/a.cpp")

# --- Not all code is analyzed: the result says so, also in the entries of a file without a problem. A warning that is made
# an error is not one, because it leaves nothing out, but it must not hide the errors after it.
file(WRITE "${WORK_DIR}/good.cpp" "int good() { return 1; }\n")
file(WRITE "${WORK_DIR}/bad.cpp" "missing_type bad() { return 1; }\n")
file(
    WRITE "${WORK_DIR}/include.cpp"
    "#include \"missing.hpp\"\nint f() { return 1; }\n"
)
file(WRITE "${WORK_DIR}/warning.cpp" "int f() { int unused; return 1; }\n")
set(hidden "int f() { int unused; return 1; }\nmissing_type g();\n")
file(WRITE "${WORK_DIR}/hidden.cpp" "${hidden}")
set(pragma "#pragma GCC diagnostic fatal \"-Wunused-variable\"\n")
file(WRITE "${WORK_DIR}/pragma.cpp" "${pragma}${hidden}")
file(WRITE "${WORK_DIR}/fatal/hidden.cpp" "${hidden}")
file(
    WRITE "${WORK_DIR}/fatal/compile_flags.txt"
    "-Wall\n-Werror\n-Wfatal-errors\n"
)

function(expect_all_analyzed expected status)
    run(${status} --hide-diagnostics --json ${ARGN})
    string(JSON all GET "${out}" 0 all_code_analyzed)
    if(NOT all STREQUAL expected)
        message(FATAL_ERROR "${ARGN}: all_code_analyzed is ${all}:\n${out}")
    endif()
    if(expected AND err MATCHES "compile errors|not analyzed")
        message(FATAL_ERROR "${ARGN}: ${err}")
    endif()
    set(err "${err}" PARENT_SCOPE)
endfunction()

set(fatal -Wall -Werror -Wfatal-errors)
expect_all_analyzed(ON 0 good.cpp --)
expect_all_analyzed(ON 0 warning.cpp -- -Wall -Werror)
expect_all_analyzed(ON 0 warning.cpp -- ${fatal})
foreach(
    arguments
    IN
    ITEMS
        "bad.cpp;good.cpp;--"
        "good.cpp;bad.cpp;--"
        "include.cpp;--"
        "hidden.cpp;--;${fatal}"
        "hidden.cpp;--;-Wfatal-errors=unused-variable"
        "pragma.cpp;--"
        "fatal/hidden.cpp"
)
    expect_all_analyzed(OFF 0 ${arguments})
    expect("${err}" "csa-complexity: compile errors")
endforeach()
expect_all_analyzed(OFF 1 good.cpp does_not_exist.cpp --)
expect("${err}" "csa-complexity: not analyzed: does_not_exist.cpp")

# --- the code of a template is only left out for an instance that shows it. Clang leaves out an initializer with an error,
# without a mark in the result of the instance, so here both are reported.
file(
    WRITE "${WORK_DIR}/instance.cpp"
    "int work(int n) { int s = 0; for (int i = 0; i < n; ++i) s += i; return s; }
template <class T> struct Sum {
    int total;
    explicit Sum(int n) : total(work(n) + T::offset) {}
};
void use(int n) { Sum<int> sum{n}; }
"
)
run(0 --hide-diagnostics instance.cpp --)
expect("${out}" ": Sum::Sum<T>\n")
expect("${out}" ": Sum<int>::Sum\n")

# A defaulted function runs code of the bases, of which this instance has none. So the template is there as well, and its
# result says that the bases can cost something.
file(
    WRITE "${WORK_DIR}/defaulted.cpp"
    "template <class... Bases> struct All : Bases... { All &operator=(All const &) = default; };
void use(All<> &a, All<> const &b) { a = b; }
"
)
run(0 defaulted.cpp --)
expect(
    "${out}"
    ": All::operator=\n    cost  = 1\n    class = at least constant O(1)\n"
)
expect("${out}" ": All<>::operator=\n")

# An instance only stands for the template in its own source file. In another one, the same code can be another function:
# here `inline namespace` makes it one, which calls another `Kernel`. So `slow.cpp` has the code of all templates, and
# `fast.cpp` only that of the member that it does not use. The order of the files does not matter.
file(
    WRITE "${WORK_DIR}/kernels/loop.hpp"
    "template <class T> struct Kernel;
template <class T> struct Loop {
    int run(int n) { return Kernel<T>::step(n); }
    int unused(int n) { return n; }
};
"
)
file(
    WRITE "${WORK_DIR}/kernels/fast.cpp"
    "namespace lib { inline namespace fast {
#include \"loop.hpp\"
template <class T> struct Kernel { static int step(int n) { return n; } };
} }
int use(int n) { return lib::Loop<int>{}.run(n); }
"
)
file(
    WRITE "${WORK_DIR}/kernels/slow.cpp"
    "namespace lib { inline namespace slow {
#include \"loop.hpp\"
template <class T> struct Kernel { static int step(int n) { int s = 0; for (int i = 0; i < n; ++i) s += i; return s; } };
} }
"
)
set(expected
    "lib::Kernel::step linear"
    "lib::Kernel<int>::step constant"
    "lib::Loop::run constant" # at least, it calls another template
    "lib::Loop::unused constant" # once for each source file
    "lib::Loop::unused constant"
    "lib::Loop<int>::run constant"
    "use constant"
)
foreach(
    sources
    IN
    ITEMS
        "kernels/fast.cpp;kernels/slow.cpp"
        "kernels/slow.cpp;kernels/fast.cpp"
)
    run(0
        --hide-diagnostics
        --json
        --path-filter=kernels/
        ${sources}
        --
    )
    string(JSON last LENGTH "${out}")
    math(EXPR last "${last} - 1")
    set(entries "")
    foreach(i RANGE ${last})
        string(JSON function GET "${out}" ${i} function)
        string(JSON class GET "${out}" ${i} class)
        list(APPEND entries "${function} ${class}")
    endforeach()
    list(SORT entries)
    if(NOT entries STREQUAL expected)
        message(FATAL_ERROR "expected ${expected}\nbut got ${entries}")
    endif()
endforeach()
