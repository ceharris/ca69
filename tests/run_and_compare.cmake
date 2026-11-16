# Run commands and compare the standard output of the last one with a file.
#
#   cmake -P run_and_compare.cmake <expected-file> <command> [args...]
#         [THEN <command> [args...]]...
#
# Every command must succeed, except one written as FAILS <command>, which
# must fail. Line endings are normalized, so the same
# expected file works on Windows. Run it in the directory the commands
# expect (ctest's WORKING_DIRECTORY).

set(args "")
set(found_script FALSE)
math(EXPR last "${CMAKE_ARGC} - 1")
foreach(i RANGE 0 ${last})
    if(found_script)
        list(APPEND args "${CMAKE_ARGV${i}}")
    elseif(CMAKE_ARGV${i} MATCHES "run_and_compare\\.cmake$")
        set(found_script TRUE)
    endif()
endforeach()

list(POP_FRONT args expected_file)
if(NOT expected_file OR NOT args)
    message(FATAL_ERROR "usage: cmake -P run_and_compare.cmake <expected> <command> [args...] [THEN ...]")
endif()

# Run the commands, separated by THEN; keep the last one's output.
set(cmd "")
set(output "")
list(APPEND args THEN)
foreach(arg IN LISTS args)
    if(arg STREQUAL "THEN")
        set(should_fail FALSE)
        list(GET cmd 0 first)
        if(first STREQUAL "FAILS")
            set(should_fail TRUE)
            list(POP_FRONT cmd)
        endif()
        execute_process(COMMAND ${cmd} RESULT_VARIABLE result
                        OUTPUT_VARIABLE output ERROR_VARIABLE errors)
        string(REPLACE ";" " " shown "${cmd}")
        if(should_fail AND result EQUAL 0)
            message(FATAL_ERROR "command succeeded but should have failed: ${shown}")
        elseif(NOT should_fail AND NOT result EQUAL 0)
            message(FATAL_ERROR "command failed (${result}): ${shown}\n${errors}")
        endif()
        set(cmd "")
    else()
        list(APPEND cmd "${arg}")
    endif()
endforeach()

file(READ "${expected_file}" expected)
string(REPLACE "\r\n" "\n" expected "${expected}")
string(REPLACE "\r\n" "\n" output "${output}")
if(NOT output STREQUAL expected)
    message(FATAL_ERROR "output differs from ${expected_file}\n"
                        "--- expected:\n${expected}--- got:\n${output}---")
endif()
