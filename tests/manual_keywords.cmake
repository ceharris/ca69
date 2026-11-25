# Check that each keyword in ca69's scanner (`keywords` in
# src/ca69/scanner.c: ca65 2.19's, then ca69's own) has an entry in the
# manual's directive reference, and that each entry is a keyword.
#
#   cmake -DSCANNER=src/ca69/scanner.c -DCHAPTER=docs/manual/src/x.md
#         -P manual_keywords.cmake
#
# An entry is a keyword in code (`.byte`) in a heading, or in the first
# cell of a table's row.

# For IN_LIST (policy CMP0057), which a script run with -P doesn't get
# from the project's CMakeLists.txt.
cmake_minimum_required(VERSION 3.20)

file(READ "${SCANNER}" scanner)
string(FIND "${scanner}" "keywords[] = {" start)
if(start EQUAL -1)
    message(FATAL_ERROR "no keyword list in ${SCANNER}")
endif()
string(SUBSTRING "${scanner}" ${start} -1 scanner)
string(FIND "${scanner}" "};" end)
string(SUBSTRING "${scanner}" 0 ${end} scanner)
string(REGEX MATCHALL "\"\\.[a-z0-9]+\"" keywords "${scanner}")
string(REPLACE "\"" "" keywords "${keywords}")
list(LENGTH keywords nkeywords)
if(nkeywords LESS 100)
    message(FATAL_ERROR "found only ${nkeywords} keywords in ${SCANNER}")
endif()

file(READ "${CHAPTER}" text)
string(REPLACE "\r\n" "\n" text "\n${text}")
string(REGEX MATCHALL "\n(#[^\n]*|\\|[^|\n]*\\|)" places "${text}")
set(entries "")
foreach(place IN LISTS places)
    string(REGEX MATCHALL "`\\.[a-z0-9]+`" found "${place}")
    string(REPLACE "`" "" found "${found}")
    list(APPEND entries ${found})
endforeach()
list(REMOVE_DUPLICATES entries)

set(missing "")
foreach(keyword IN LISTS keywords)
    if(NOT keyword IN_LIST entries)
        list(APPEND missing "${keyword}")
    endif()
endforeach()
set(extra "")
foreach(entry IN LISTS entries)
    if(NOT entry IN_LIST keywords)
        list(APPEND extra "${entry}")
    endif()
endforeach()
if(missing OR extra)
    string(REPLACE ";" " " missing "${missing}")
    string(REPLACE ";" " " extra "${extra}")
    message(FATAL_ERROR "${CHAPTER}:\n  no entry for: ${missing}\n  an entry for what isn't a keyword: ${extra}")
endif()
message(STATUS "${nkeywords} keywords, each with an entry in ${CHAPTER}")
