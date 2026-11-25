# Check that each option in a tool's --help is in its chapter of the
# manual, so that the manual can't fall behind the tool.
#
#   cmake -DTOOL=path/to/tool -DCHAPTER=docs/manual/src/x.md
#         -P manual_options.cmake
#
# An option is a word starting with '-' at the start of a line of the
# help that starts with two spaces and '-', or after ", " in its first
# column ("-i, --ignore-case"). The chapter must have it in code, as
# `-o` or `-o FILE`, or in bold, as **-o** (a man page's style).

execute_process(COMMAND "${TOOL}" --help
    RESULT_VARIABLE result OUTPUT_VARIABLE help ERROR_VARIABLE help)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "${TOOL} --help failed (${result}):\n${help}")
endif()
file(READ "${CHAPTER}" text)

string(REPLACE "\r\n" "\n" help "${help}")
string(REPLACE "\n" ";" lines "${help}")
set(options "")
foreach(line IN LISTS lines)
    # The option's column: up to two spaces in a row, or the line's end.
    if(NOT line MATCHES "^  (-[^ ].*)$")
        continue()
    endif()
    string(REGEX REPLACE "  .*" "" column "${CMAKE_MATCH_1}")
    string(REGEX MATCHALL "(^|, )-[-A-Za-z0-9]+" found "${column}")
    foreach(option IN LISTS found)
        string(REGEX REPLACE "^, " "" option "${option}")
        list(APPEND options "${option}")
    endforeach()
endforeach()
if(NOT options)
    message(FATAL_ERROR "found no options in ${TOOL} --help")
endif()

set(missing "")
foreach(option IN LISTS options)
    string(FIND "${text}" "`${option}`" at)
    if(at EQUAL -1)
        string(FIND "${text}" "`${option} " at)
    endif()
    if(at EQUAL -1)
        string(FIND "${text}" "**${option}**" at)
    endif()
    if(at EQUAL -1)
        list(APPEND missing "${option}")
    endif()
endforeach()
if(missing)
    string(REPLACE ";" " " missing "${missing}")
    message(FATAL_ERROR "${CHAPTER} doesn't describe these options of ${TOOL}: ${missing}")
endif()
list(LENGTH options n)
message(STATUS "${n} options of ${TOOL}, all in ${CHAPTER}")
