# Check the VS Code extension's grammar words (editors/vscode/syntaxes/
# words.json) against ca69: its keyword lists, together, are the
# keywords in src/ca69/scanner.c, each in one list; its mnemonic lists
# are the 6809's and the 6309's mnemonics in src/common/opcodes.c.
# Also check that the extension's descriptions of the mnemonics
# (editors/vscode/data/mnemonics.json) are of those mnemonics, and that
# its version (its package.json) is the project's.
#
#   cmake -DWORDS=editors/vscode/syntaxes/words.json
#         -DMNEMONICS=editors/vscode/data/mnemonics.json
#         -DPACKAGE=editors/vscode/package.json
#         -DSCANNER=src/ca69/scanner.c -DOPCODES=src/common/opcodes.c
#         -DVERSION=x.y.z -P vscode_words.cmake

# For IN_LIST (policy CMP0057), which a script run with -P doesn't get
# from the project's CMakeLists.txt.
cmake_minimum_required(VERSION 3.20)

set(errors "")

# The words of a list in words.json, in ${out}.
function(word_list out key)
    string(JSON n LENGTH "${words_json}" ${key})
    set(list "")
    if(n GREATER 0)
        math(EXPR last "${n} - 1")
        foreach(i RANGE ${last})
            string(JSON w GET "${words_json}" ${key} ${i})
            list(APPEND list "${w}")
        endforeach()
    endif()
    set(${out} "${list}" PARENT_SCOPE)
endfunction()

# Add to errors what is in one list and not the other.
function(compare what expected actual)
    set(missing "")
    foreach(w IN LISTS expected)
        if(NOT w IN_LIST actual)
            list(APPEND missing "${w}")
        endif()
    endforeach()
    set(extra "")
    foreach(w IN LISTS actual)
        if(NOT w IN_LIST expected)
            list(APPEND extra "${w}")
        endif()
    endforeach()
    if(missing OR extra)
        string(REPLACE ";" " " missing "${missing}")
        string(REPLACE ";" " " extra "${extra}")
        set(errors "${errors}\n  ${what}: missing: ${missing}; not ca69's: ${extra}" PARENT_SCOPE)
    endif()
endfunction()

file(READ "${WORDS}" words_json)

# Keywords.
file(READ "${SCANNER}" scanner)
string(FIND "${scanner}" "keywords[] = {" start)
if(start EQUAL -1)
    message(FATAL_ERROR "no keyword list in ${SCANNER}")
endif()
string(SUBSTRING "${scanner}" ${start} -1 scanner)
string(FIND "${scanner}" "};" end)
string(SUBSTRING "${scanner}" 0 ${end} scanner)
string(REGEX MATCHALL "\"\\.[a-z0-9]+\"" keywords "${scanner}")
string(REGEX REPLACE "\"\\.([a-z0-9]+)\"" "\\1" keywords "${keywords}")
list(LENGTH keywords nkeywords)
if(nkeywords LESS 100)
    message(FATAL_ERROR "found only ${nkeywords} keywords in ${SCANNER}")
endif()

set(all "")
foreach(key directives blocks conditionals functions variables operators unsupported)
    word_list(list ${key})
    foreach(w IN LISTS list)
        if(w IN_LIST all)
            set(errors "${errors}\n  .${w} is in more than one list")
        endif()
    endforeach()
    list(APPEND all ${list})
endforeach()
compare("keywords" "${keywords}" "${all}")

# Mnemonics: a table entry is a macro, ending in _6309 for the 6309's.
file(STRINGS "${OPCODES}" entries REGEX "^    [A-Z0-9_]+\\(\"[a-z0-9]+\"")
set(m6809 "")
set(m6309 "")
foreach(e IN LISTS entries)
    string(REGEX MATCH "^    ([A-Z0-9_]+)\\(\"([a-z0-9]+)\"" _ "${e}")
    # Kept before if(MATCHES), which sets CMAKE_MATCH_n anew.
    set(macro "${CMAKE_MATCH_1}")
    set(mnemonic "${CMAKE_MATCH_2}")
    if(macro MATCHES "_6309$")
        list(APPEND m6309 "${mnemonic}")
    else()
        list(APPEND m6809 "${mnemonic}")
    endif()
endforeach()
list(LENGTH m6809 n6809)
if(n6809 LESS 100)
    message(FATAL_ERROR "found only ${n6809} 6809 mnemonics in ${OPCODES}")
endif()
word_list(list mnemonics6809)
compare("6809 mnemonics" "${m6809}" "${list}")
word_list(list mnemonics6309)
compare("6309 mnemonics" "${m6309}" "${list}")

# The descriptions: an object, each mnemonic's description by name.
file(READ "${MNEMONICS}" mnemonics_json)
string(JSON n LENGTH "${mnemonics_json}")
set(described "")
math(EXPR last "${n} - 1")
foreach(i RANGE ${last})
    string(JSON m MEMBER "${mnemonics_json}" ${i})
    string(JSON d GET "${mnemonics_json}" ${m})
    if(d STREQUAL "")
        set(errors "${errors}\n  ${MNEMONICS}: ${m} has no description")
    endif()
    list(APPEND described "${m}")
endforeach()
set(both ${m6809} ${m6309})
compare("descriptions in ${MNEMONICS}" "${both}" "${described}")

# The version.
file(READ "${PACKAGE}" package_json)
string(JSON package_version GET "${package_json}" version)
if(NOT package_version STREQUAL VERSION)
    set(errors "${errors}\n  ${PACKAGE}'s version is ${package_version}, not the project's ${VERSION}")
endif()

if(errors)
    message(FATAL_ERROR "${WORDS}:${errors}")
endif()
list(LENGTH all nall)
list(LENGTH m6309 n6309)
message(STATUS "${nall} keywords, ${n6809} 6809 and ${n6309} 6309 mnemonics, each described, version ${VERSION}: as ca69's")
