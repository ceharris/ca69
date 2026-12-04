# Install the build into a scratch prefix and check what is there: each
# tool, which runs and gives the version, the documents, and the man pages
# if they were made (MAN_PAGES ON), or none if not.
#
#   cmake -DBUILD_DIR=... -DCONFIG=... -DPREFIX=... -DBINDIR=bin
#         -DDOCDIR=share/doc/ca69 -DMANDIR=share/man -DMAN_PAGES=ON|OFF
#         -DEXE=... -DVERSION=...
#         -P install_check.cmake

file(REMOVE_RECURSE "${PREFIX}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIR}" --config "${CONFIG}"
            --prefix "${PREFIX}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "cmake --install failed:\n${output}")
endif()

foreach(tool ca69 cl69 ld69 ar69 od69 tr69)
    set(path "${PREFIX}/${BINDIR}/${tool}${EXE}")
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "not installed: ${path}")
    endif()
    execute_process(COMMAND "${path}" --version
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0 OR NOT output MATCHES "^${tool} ${VERSION}\r?\n$")
        message(FATAL_ERROR "${path} --version gave (${result}): ${output}")
    endif()
endforeach()

foreach(doc LICENSE README.md)
    if(NOT EXISTS "${PREFIX}/${DOCDIR}/${doc}")
        message(FATAL_ERROR "not installed: ${PREFIX}/${DOCDIR}/${doc}")
    endif()
endforeach()

foreach(tool ca69 cl69 ld69 ar69 od69 tr69)
    set(page "${PREFIX}/${MANDIR}/man1/${tool}.1")
    if(MAN_PAGES AND NOT EXISTS "${page}")
        message(FATAL_ERROR "not installed: ${page}")
    elseif(NOT MAN_PAGES AND EXISTS "${page}")
        message(FATAL_ERROR "installed, but not made: ${page}")
    endif()
endforeach()
