# SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
#
# SPDX-License-Identifier: MPL-2.0

# in seconds, for each time that a test runs csa-complexity
set(RUN_TIMEOUT 60)

# runs csa-complexity in WORK_DIR, checks its exit status, and sets `out` and `err`
function(run expected_status)
    execute_process(
        COMMAND "${CSA}" ${ARGN}
        WORKING_DIRECTORY "${WORK_DIR}"
        TIMEOUT ${RUN_TIMEOUT}
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
    )
    if(NOT rc STREQUAL expected_status)
        message(
            FATAL_ERROR
            "${ARGN}: exit status ${rc}, expected ${expected_status}\n${out}${err}"
        )
    endif()
    set(out "${out}" PARENT_SCOPE)
    set(err "${err}" PARENT_SCOPE)
endfunction()

function(expect text part)
    string(FIND "${text}" "${part}" pos)
    if(pos LESS 0)
        message(FATAL_ERROR "'${part}' not found in:\n${text}")
    endif()
endfunction()
