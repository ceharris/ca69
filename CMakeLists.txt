cmake_minimum_required(VERSION 3.20)

project(ca69
    VERSION 1.1.1
    DESCRIPTION "Cross-assembler and linker for the Motorola 6809 and Hitachi 6309"
    LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

option(CA69_WERROR "Treat compiler warnings as errors" OFF)
option(CA69_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(CA69_LWASM_CHECK "Add golden-check/golden-update targets (requires lwasm and Python 3)" OFF)
option(CA69_CA65_CHECK "Add ca65ref-check/ca65ref-update targets (requires cc65 and Python 3)" OFF)
option(CA69_AS9_CHECK "Add as9ref-check/as9ref-update targets (requires as9 and Python 3)" OFF)
option(CA69_A09_CHECK "Add a09ref-check/a09ref-update targets (requires a09 and Python 3)" OFF)
option(CA69_ASMB_CHECK "Add asmbref-check/asmbref-update targets (requires flexemu and Python 3)" OFF)
option(CA69_MAN "Make and install the man pages when pandoc is found" ON)
option(CA69_MANUAL "Add the manual target: the user's manual as HTML and a PDF (requires mdBook, Python 3, Chrome or Chromium, and pandoc)" OFF)

# Warning flags, applied to our own targets only.
add_library(ca69_warnings INTERFACE)
if(MSVC)
    target_compile_options(ca69_warnings INTERFACE /W4)
    # Don't nag about standard C functions such as fopen.
    target_compile_definitions(ca69_warnings INTERFACE _CRT_SECURE_NO_WARNINGS)
    if(CA69_WERROR)
        target_compile_options(ca69_warnings INTERFACE /WX)
    endif()
else()
    target_compile_options(ca69_warnings INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Wformat=2
        -Wstrict-prototypes -Wmissing-prototypes)
    if(CA69_WERROR)
        target_compile_options(ca69_warnings INTERFACE -Werror)
    endif()
endif()

if(CA69_SANITIZE)
    # -fno-sanitize-recover makes UBSan findings fail the test instead of
    # just printing a message.
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all
                        -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# Where cmake --install puts things (bin, share/doc/ca69, ...).
include(GNUInstallDirs)

configure_file(src/common/version.h.in ${PROJECT_BINARY_DIR}/generated/version.h @ONLY)

# The man pages (docs/man), made by pandoc in build/man with the rest of
# the build, and installed in share/man/man1, when pandoc is found (and
# CA69_MAN is on; the manual needs them). Without pandoc they are left
# out, and nothing else needs them. (Before the tests, whose install
# test checks them.)
set(CA69_MAN_PAGES OFF)
if(CA69_MANUAL)
    find_program(PANDOC_EXECUTABLE pandoc REQUIRED)
    set(CA69_MAN_PAGES ON)
elseif(CA69_MAN)
    find_program(PANDOC_EXECUTABLE pandoc)
    if(PANDOC_EXECUTABLE)
        set(CA69_MAN_PAGES ON)
    endif()
endif()
if(CA69_MAN_PAGES)
    # The man pages' date, when CMake was configured (or SOURCE_DATE_EPOCH),
    # as "November 5, 2026", a form man readers parse.
    string(TIMESTAMP _man_month "%B")
    string(TIMESTAMP _man_day "%d")
    math(EXPR _man_day "${_man_day}")
    string(TIMESTAMP _man_year "%Y")
    set(_man_pages "")
    foreach(tool ca69 cl69 ld69 ar69 od69 tr69)
        set(_man_page ${PROJECT_BINARY_DIR}/man/${tool}.1)
        add_custom_command(OUTPUT ${_man_page}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${PROJECT_BINARY_DIR}/man
            COMMAND ${PANDOC_EXECUTABLE} --standalone --from markdown-smart --to man
                    --metadata "footer=ca69 ${PROJECT_VERSION}"
                    --metadata "date=${_man_month} ${_man_day}, ${_man_year}"
                    ${PROJECT_SOURCE_DIR}/docs/man/${tool}.1.md
                    --output ${_man_page}
            DEPENDS ${PROJECT_SOURCE_DIR}/docs/man/${tool}.1.md
            COMMENT "Making the man page ${tool}.1"
            VERBATIM)
        list(APPEND _man_pages ${_man_page})
    endforeach()
    add_custom_target(man ALL DEPENDS ${_man_pages})
    install(FILES ${_man_pages} DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
    message(STATUS "Man pages: made with ${PANDOC_EXECUTABLE}")
elseif(CA69_MAN)
    message(STATUS "Man pages: not made (pandoc not found)")
else()
    message(STATUS "Man pages: not made (CA69_MAN is off)")
endif()

enable_testing()

add_subdirectory(src/common)
add_subdirectory(src/ar69)
add_subdirectory(src/ca69)
add_subdirectory(src/cl69)
add_subdirectory(src/ld69)
add_subdirectory(src/od69)
add_subdirectory(src/tr69)
add_subdirectory(tests)

# cmake --install: the six tools in bin, the license and the README in
# share/doc/ca69 (under the prefix, /usr/local by default).
install(TARGETS ca69 cl69 ld69 ar69 od69 tr69
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES LICENSE README.md
    DESTINATION ${CMAKE_INSTALL_DOCDIR})

if(CA69_LWASM_CHECK)
    find_program(LWASM_EXECUTABLE lwasm REQUIRED)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(_golden_cmd ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/golden.py)
    add_custom_target(golden-check
        COMMAND ${_golden_cmd} check --lwasm ${LWASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/golden
        COMMENT "Checking golden files against lwasm"
        USES_TERMINAL)
    add_custom_target(golden-update
        COMMAND ${_golden_cmd} update --lwasm ${LWASM_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/golden
        COMMENT "Updating golden files from lwasm"
        USES_TERMINAL)
endif()

if(CA69_CA65_CHECK)
    find_program(CA65_EXECUTABLE ca65 REQUIRED)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    get_filename_component(_cc65_bin ${CA65_EXECUTABLE} DIRECTORY)
    set(_ca65ref_cmd ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/ca65ref.py)
    add_custom_target(ca65ref-check
        COMMAND ${_ca65ref_cmd} check --cc65-bin ${_cc65_bin} ${PROJECT_SOURCE_DIR}/tests/ca65
        COMMENT "Checking the tests compared with ca65 against ca65"
        USES_TERMINAL)
    add_custom_target(ca65ref-update
        COMMAND ${_ca65ref_cmd} update --cc65-bin ${_cc65_bin} ${PROJECT_SOURCE_DIR}/tests/ca65
        COMMENT "Updating the tests compared with ca65 from ca65"
        USES_TERMINAL)
endif()

if(CA69_AS9_CHECK)
    find_program(AS9_EXECUTABLE as9 HINTS ${PROJECT_SOURCE_DIR}/../as9 REQUIRED)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(_as9ref_cmd ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/as9ref.py)
    add_custom_target(as9ref-check
        COMMAND ${_as9ref_cmd} check --as9 ${AS9_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/as9
        COMMENT "Checking the tests compared with as9 against as9"
        USES_TERMINAL)
    add_custom_target(as9ref-update
        COMMAND ${_as9ref_cmd} update --as9 ${AS9_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/as9
        COMMENT "Updating the tests compared with as9 from as9"
        USES_TERMINAL)
endif()

if(CA69_A09_CHECK)
    find_program(A09_EXECUTABLE NAMES a09-1_68 a09 REQUIRED)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(_a09ref_cmd ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/a09ref.py)
    add_custom_target(a09ref-check
        COMMAND ${_a09ref_cmd} check --a09 ${A09_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/a09
        COMMENT "Checking the tests compared with a09 against a09"
        USES_TERMINAL)
    add_custom_target(a09ref-update
        COMMAND ${_a09ref_cmd} update --a09 ${A09_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/a09
        COMMENT "Updating the tests compared with a09 from a09"
        USES_TERMINAL)
endif()

if(CA69_ASMB_CHECK)
    find_program(FLEXEMU_EXECUTABLE flexemu REQUIRED)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(_asmbref_cmd ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/asmbref.py)
    set(_asmbref_sources ${PROJECT_SOURCE_DIR}/tests/asmb ${PROJECT_SOURCE_DIR}/tests/link/flex.asm)
    add_custom_target(asmbref-check
        COMMAND ${_asmbref_cmd} check --flexemu ${FLEXEMU_EXECUTABLE} ${_asmbref_sources}
        COMMENT "Checking the tests compared with ASMB against ASMB"
        USES_TERMINAL)
    add_custom_target(asmbref-update
        COMMAND ${_asmbref_cmd} update --flexemu ${FLEXEMU_EXECUTABLE} ${_asmbref_sources}
        COMMENT "Updating the tests compared with ASMB from ASMB"
        USES_TERMINAL)
endif()

# The user's manual (docs/manual): the HTML in build/manual/html and the
# PDF in build/manual/ca69-manual.pdf, with the man pages (above). Never
# needed by the build.
if(CA69_MANUAL)
    find_program(MDBOOK_EXECUTABLE mdbook REQUIRED)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    find_program(CHROME_EXECUTABLE
        NAMES google-chrome google-chrome-stable chromium chromium-browser
              "Google Chrome" Chromium
        PATHS "/Applications/Google Chrome.app/Contents/MacOS"
              "/Applications/Chromium.app/Contents/MacOS"
        REQUIRED)
    set(_manual_out ${PROJECT_BINARY_DIR}/manual)
    set(_manual_cmd ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/manual-pdf.py)
    add_custom_target(manual
        COMMAND ${CMAKE_COMMAND} -E env
                "MDBOOK_BOOK__TITLE=ca69 ${PROJECT_VERSION} User's Manual"
                ${MDBOOK_EXECUTABLE} build ${PROJECT_SOURCE_DIR}/docs/manual
                --dest-dir ${_manual_out}/html
        COMMAND ${_manual_cmd} check-links ${_manual_out}/html
        COMMAND ${_manual_cmd} pdf
                --summary ${PROJECT_SOURCE_DIR}/docs/manual/src/SUMMARY.md
                --chrome ${CHROME_EXECUTABLE}
                --title "ca69 User's Manual" --version ${PROJECT_VERSION}
                ${_manual_out}/html ${_manual_out}/ca69-manual.pdf
        COMMENT "Building the user's manual"
        VERBATIM
        USES_TERMINAL)
    add_dependencies(manual man)
endif()
