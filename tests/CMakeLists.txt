add_library(ca69_testsupport STATIC
    support/test.c
    support/golden.c)
target_include_directories(ca69_testsupport PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/support)
target_link_libraries(ca69_testsupport PUBLIC ca69common PRIVATE ca69_warnings)

# ca69_unit_test(<name> [LIBS <lib>...] [ARGS <arg>...]):
# build unit/<name>.c, link it with the test support library plus LIBS, and
# register it with ctest, passing ARGS.
function(ca69_unit_test name)
    cmake_parse_arguments(PARSE_ARGV 1 T "" "" "LIBS;ARGS")
    add_executable(${name} unit/${name}.c)
    target_link_libraries(${name} PRIVATE ca69_testsupport ${T_LIBS} ca69_warnings)
    add_test(NAME ${name} COMMAND ${name} ${T_ARGS})
endfunction()

ca69_unit_test(test_mem)
ca69_unit_test(test_strbuf)
ca69_unit_test(test_strpool)
ca69_unit_test(test_diag)
ca69_unit_test(test_fileio)
ca69_unit_test(test_opcodes)
ca69_unit_test(test_objfile)
ca69_unit_test(test_libfile)
ca69_unit_test(test_scanner LIBS ca69asm)
ca69_unit_test(test_expr LIBS ca69asm)
ca69_unit_test(test_symtab LIBS ca69asm)
ca69_unit_test(test_asm LIBS ca69asm)
ca69_unit_test(test_objout LIBS ca69asm)
ca69_unit_test(test_config LIBS ld69lib)
ca69_unit_test(test_link LIBS ld69lib)
ca69_unit_test(test_tr69 LIBS tr69lib)

# Every golden file must parse cleanly and have an expectation on every line.
file(GLOB CA69_GOLDEN_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/golden/*.gold)
ca69_unit_test(test_golden ARGS ${CA69_GOLDEN_FILES})

# ca69 must assemble every line of these golden files to the recorded bytes.
# A file is added here once ca69 supports everything it contains.
set(CA69_ENCODING_FILES
    6809-inherent.gold
    6809-memory.gold
    6809-indexed.gold
    6809-branches.gold
    6809-registers.gold
    6309-instructions.gold
    6309-registers.gold
    6309-indexed.gold
    smoke.gold)
list(TRANSFORM CA69_ENCODING_FILES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/golden/)
ca69_unit_test(test_encoding LIBS ca69asm ARGS ${CA69_ENCODING_FILES})

# Smoke tests for the executables. Windows writes "\r\n" line endings.
add_test(NAME ca69_version COMMAND ca69 --version)
set_tests_properties(ca69_version PROPERTIES
    PASS_REGULAR_EXPRESSION "^ca69 ${PROJECT_VERSION}\r?\n$")
add_test(NAME ld69_version COMMAND ld69 --version)
set_tests_properties(ld69_version PROPERTIES
    PASS_REGULAR_EXPRESSION "^ld69 ${PROJECT_VERSION}\r?\n$")
# cmake --install puts the tools (and the man pages, when made) where the
# manual says, and the tools run (install_check.cmake).
add_test(NAME install
    COMMAND ${CMAKE_COMMAND}
        -DBUILD_DIR=${PROJECT_BINARY_DIR}
        -DCONFIG=$<CONFIG>
        -DPREFIX=${CMAKE_CURRENT_BINARY_DIR}/install-test
        -DBINDIR=${CMAKE_INSTALL_BINDIR}
        -DDOCDIR=${CMAKE_INSTALL_DOCDIR}
        -DMANDIR=${CMAKE_INSTALL_MANDIR}
        -DMAN_PAGES=${CA69_MAN_PAGES}
        -DEXE=${CMAKE_EXECUTABLE_SUFFIX}
        -DVERSION=${PROJECT_VERSION}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/install_check.cmake)
# cl69: what it makes, names and deletes, and its errors.
add_test(NAME cl69_driver
    COMMAND ${CMAKE_COMMAND} -DCL69=$<TARGET_FILE:cl69>
            -DDATA=${CMAKE_CURRENT_SOURCE_DIR}/data/cl69
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/cl69-work
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cl69_check.cmake)
# The manual (docs/manual): each option in a tool's --help is in its
# chapter on options (manual_options.cmake), each of ca69's keywords is
# in its directive reference (manual_keywords.cmake), and its examples
# (docs/manual/examples) assemble and give the output it shows.
set(MANUAL_DIR ${PROJECT_SOURCE_DIR}/docs/manual)
add_test(NAME manual_ca69_options
    COMMAND ${CMAKE_COMMAND} -DTOOL=$<TARGET_FILE:ca69>
            -DCHAPTER=${MANUAL_DIR}/src/ca69-usage.md
            -P ${CMAKE_CURRENT_SOURCE_DIR}/manual_options.cmake)
add_test(NAME manual_ld69_options
    COMMAND ${CMAKE_COMMAND} -DTOOL=$<TARGET_FILE:ld69>
            -DCHAPTER=${MANUAL_DIR}/src/ld69-usage.md
            -P ${CMAKE_CURRENT_SOURCE_DIR}/manual_options.cmake)
foreach(tool cl69 ar69 od69 tr69)
    add_test(NAME manual_${tool}_options
        COMMAND ${CMAKE_COMMAND} -DTOOL=$<TARGET_FILE:${tool}>
                -DCHAPTER=${MANUAL_DIR}/src/${tool}.md
                -P ${CMAKE_CURRENT_SOURCE_DIR}/manual_options.cmake)
endforeach()
# Each option in each tool's --help is in its man page (docs/man) too.
foreach(tool ca69 cl69 ld69 ar69 od69 tr69)
    add_test(NAME manual_${tool}_man_options
        COMMAND ${CMAKE_COMMAND} -DTOOL=$<TARGET_FILE:${tool}>
                -DCHAPTER=${PROJECT_SOURCE_DIR}/docs/man/${tool}.1.md
                -P ${CMAKE_CURRENT_SOURCE_DIR}/manual_options.cmake)
endforeach()
add_test(NAME manual_ca69_keywords
    COMMAND ${CMAKE_COMMAND} -DSCANNER=${PROJECT_SOURCE_DIR}/src/ca69/scanner.c
            -DCHAPTER=${MANUAL_DIR}/src/ca69-directives.md
            -P ${CMAKE_CURRENT_SOURCE_DIR}/manual_keywords.cmake)
# The VS Code extension's grammar words, descriptions of the mnemonics
# and version (editors/vscode).
add_test(NAME vscode_grammar_words
    COMMAND ${CMAKE_COMMAND}
            -DWORDS=${PROJECT_SOURCE_DIR}/editors/vscode/syntaxes/words.json
            -DMNEMONICS=${PROJECT_SOURCE_DIR}/editors/vscode/data/mnemonics.json
            -DPACKAGE=${PROJECT_SOURCE_DIR}/editors/vscode/package.json
            -DSCANNER=${PROJECT_SOURCE_DIR}/src/ca69/scanner.c
            -DOPCODES=${PROJECT_SOURCE_DIR}/src/common/opcodes.c
            -DVERSION=${PROJECT_VERSION}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/vscode_words.cmake)
add_test(NAME manual_ca69_example_dump
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${MANUAL_DIR}/examples/ca69/example.dump
            $<TARGET_FILE:ca69> --dump-code example.s
    WORKING_DIRECTORY ${MANUAL_DIR}/examples/ca69)
add_test(NAME manual_ca69_print
    COMMAND ca69 -o ${CMAKE_CURRENT_BINARY_DIR}/manual-print.o print.s
    WORKING_DIRECTORY ${MANUAL_DIR}/examples/ca69)
foreach(example scopes segments macros structs)
    add_test(NAME manual_ca69_${example}
        COMMAND ca69 -o ${CMAKE_CURRENT_BINARY_DIR}/manual-${example}.o ${example}.s
        WORKING_DIRECTORY ${MANUAL_DIR}/examples/ca69)
endforeach()
# The example of -A, built with cl69 as its chapter shows, in a copy in
# the build tree (cmake takes -A and -Wl as its own options, so the long
# forms).
set(dir ${CMAKE_CURRENT_BINARY_DIR}/manual-ca69-blocks)
file(MAKE_DIRECTORY ${dir})
add_test(NAME manual_ca69_blocks
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${MANUAL_DIR}/examples/ca69/blocks.s19
            ${CMAKE_COMMAND} -E copy ${MANUAL_DIR}/examples/ca69/blocks.s .
            THEN ${CMAKE_COMMAND} -E rm -f blocks.s19
            THEN $<TARGET_FILE:cl69> --absolute -o blocks.s19 --ld-args --entry,start blocks.s
            THEN ${CMAKE_COMMAND} -E cat blocks.s19
    WORKING_DIRECTORY ${dir})
# The ld69 example: two modules linked for a ROM, each output compared
# with the one its chapter shows. Each test copies the sources into a
# directory of its own in the build tree and works there.
foreach(output rom.s19 rom.map rom.lbl)
    set(dir ${CMAKE_CURRENT_BINARY_DIR}/manual-ld69-${output})
    file(MAKE_DIRECTORY ${dir})
    set(src ${MANUAL_DIR}/examples/ld69)
    add_test(NAME manual_ld69_${output}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${src}/${output}
                ${CMAKE_COMMAND} -E copy ${src}/main.s ${src}/acia.s ${src}/rom.cfg .
                THEN $<TARGET_FILE:ca69> -g main.s
                THEN $<TARGET_FILE:ca69> -g acia.s
                THEN $<TARGET_FILE:ld69> --config rom.cfg -o rom.s19 --mapfile rom.map
                     -Ln rom.lbl --entry reset main.o acia.o
                THEN ${CMAKE_COMMAND} -E cat ${output}
        WORKING_DIRECTORY ${dir})
endforeach()
# The same ROM, with acia.o in a library found with --lib-path (cmake
# takes -L as its own option).
set(dir ${CMAKE_CURRENT_BINARY_DIR}/manual-ld69-library)
file(MAKE_DIRECTORY ${dir}/lib)
add_test(NAME manual_ld69_library
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${MANUAL_DIR}/examples/ld69/rom.s19
            ${CMAKE_COMMAND} -E copy ${src}/main.s ${src}/acia.s ${src}/rom.cfg .
            THEN ${CMAKE_COMMAND} -E rm -f lib/board.lib
            THEN $<TARGET_FILE:ca69> main.s
            THEN $<TARGET_FILE:ca69> acia.s
            THEN $<TARGET_FILE:ar69> r lib/board.lib acia.o
            THEN $<TARGET_FILE:ld69> --config rom.cfg -o rom.s19 --lib-path lib
                 --entry reset main.o board.lib
            THEN ${CMAKE_COMMAND} -E cat rom.s19
    WORKING_DIRECTORY ${dir})
# od69's dumps: an object from ca69's example, and a library of the ld69
# example's acia.o.
add_test(NAME manual_od69_object
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${MANUAL_DIR}/examples/ca69/example.od69
            $<TARGET_FILE:ca69> -o ${CMAKE_CURRENT_BINARY_DIR}/manual-od69-example.o example.s
            THEN $<TARGET_FILE:od69> ${CMAKE_CURRENT_BINARY_DIR}/manual-od69-example.o
    WORKING_DIRECTORY ${MANUAL_DIR}/examples/ca69)
set(dir ${CMAKE_CURRENT_BINARY_DIR}/manual-od69-library)
file(MAKE_DIRECTORY ${dir})
add_test(NAME manual_od69_library
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${MANUAL_DIR}/examples/ld69/board.od69
            ${CMAKE_COMMAND} -E copy ${MANUAL_DIR}/examples/ld69/acia.s .
            THEN ${CMAKE_COMMAND} -E rm -f board.lib
            THEN $<TARGET_FILE:ca69> acia.s
            THEN $<TARGET_FILE:ar69> r board.lib acia.o
            THEN $<TARGET_FILE:od69> board.lib
    WORKING_DIRECTORY ${dir})
# tr69's example: the translation and the linker configuration it shows.
# The a09 example: one version's translation.
add_test(NAME manual_tr69_greet
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${MANUAL_DIR}/examples/tr69/greet.s
            $<TARGET_FILE:tr69> --dialect a09 --define VER=2
                -o ${CMAKE_CURRENT_BINARY_DIR}/manual-tr69-greet.s greet.asm
            THEN ${CMAKE_COMMAND} -E cat ${CMAKE_CURRENT_BINARY_DIR}/manual-tr69-greet.s
    WORKING_DIRECTORY ${MANUAL_DIR}/examples/tr69)
# The asmb example: the translation, with its macro expanded, and the
# configuration for a FLEX binary.
foreach(ext s cfg)
    set(out ${CMAKE_CURRENT_BINARY_DIR}/manual-tr69-banner-${ext})
    add_test(NAME manual_tr69_banner.${ext}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${MANUAL_DIR}/examples/tr69/banner.${ext}
                $<TARGET_FILE:tr69> --dialect asmb -o ${out}.s --ld-config ${out}.cfg
                    banner.asm
                THEN ${CMAKE_COMMAND} -E cat ${out}.${ext}
        WORKING_DIRECTORY ${MANUAL_DIR}/examples/tr69)
endforeach()
foreach(ext s cfg)
    set(out ${CMAKE_CURRENT_BINARY_DIR}/manual-tr69-${ext})
    add_test(NAME manual_tr69_hello.${ext}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${MANUAL_DIR}/examples/tr69/hello.${ext}
                $<TARGET_FILE:tr69> --dialect as9 -o ${out}.s --ld-config ${out}.cfg
                    hello.asm
                THEN ${CMAKE_COMMAND} -E cat ${out}.${ext}
        WORKING_DIRECTORY ${MANUAL_DIR}/examples/tr69)
endforeach()
# The getting-started project (docs/manual/examples/start): built once
# in the build tree (the fixture manual_start), then each output compared
# with the one its chapter shows.
set(start_src ${MANUAL_DIR}/examples/start)
set(start_dir ${CMAKE_CURRENT_BINARY_DIR}/manual-start)
file(MAKE_DIRECTORY ${start_dir})
add_test(NAME manual_start_build
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
            ${CMAKE_COMMAND} -E copy ${start_src}/board.inc ${start_src}/serial.s
                ${start_src}/hello.s ${start_src}/board.cfg .
            THEN ${CMAKE_COMMAND} -E rm -f board.lib
            THEN $<TARGET_FILE:ca69> serial.s
            THEN $<TARGET_FILE:ca69> hello.s
            THEN $<TARGET_FILE:ar69> r board.lib serial.o
    WORKING_DIRECTORY ${start_dir})
set_tests_properties(manual_start_build PROPERTIES FIXTURES_SETUP manual_start)
add_test(NAME manual_start_hello.s19
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${start_src}/hello.s19
            $<TARGET_FILE:ld69> --config board.cfg -o hello.s19 hello.o serial.o
            THEN ${CMAKE_COMMAND} -E cat hello.s19
    WORKING_DIRECTORY ${start_dir})
add_test(NAME manual_start_hello.map
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${start_src}/hello.map
            $<TARGET_FILE:ld69> --config board.cfg -o map.s19 --mapfile hello.map
                hello.o serial.o
            THEN ${CMAKE_COMMAND} -E cat hello.map
    WORKING_DIRECTORY ${start_dir})
add_test(NAME manual_start_library
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${start_src}/hello.s19
            $<TARGET_FILE:ld69> --config board.cfg -o lib.s19 hello.o board.lib
            THEN ${CMAKE_COMMAND} -E cat lib.s19
    WORKING_DIRECTORY ${start_dir})
add_test(NAME manual_start_od69
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${start_src}/board.od69 $<TARGET_FILE:od69> board.lib
    WORKING_DIRECTORY ${start_dir})
# The library before the object that needs it: the error the chapter shows.
add_test(NAME manual_start_wrong_order
    COMMAND ld69 --config board.cfg -o wrong.s19 board.lib hello.o
    WORKING_DIRECTORY ${start_dir})
set_tests_properties(manual_start_hello.s19 manual_start_hello.map
    manual_start_library manual_start_od69 manual_start_wrong_order
    PROPERTIES FIXTURES_REQUIRED manual_start)

# The CoCo's chapter (start-coco.md): its coco.cfg links a stand-in for
# the ROMs' sources, which aren't in ca69's source, with the same ORG
# blocks, to two 8K images. (tools/cocorom_check.py builds the real ones.)
set(coco_dir ${CMAKE_CURRENT_BINARY_DIR}/manual-coco)
file(MAKE_DIRECTORY ${coco_dir})
add_test(NAME manual_start_coco
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/data/coco/roms.sha1
            $<TARGET_FILE:tr69> --dialect a09 -o basic.s
                ${CMAKE_CURRENT_SOURCE_DIR}/data/coco/standin.asm
            THEN $<TARGET_FILE:ca69> basic.s
            THEN $<TARGET_FILE:ld69> --config ${MANUAL_DIR}/examples/coco/coco.cfg basic.o
            THEN ${CMAKE_COMMAND} -E sha1sum bas13.rom extbas11.rom
    WORKING_DIRECTORY ${coco_dir})
set_tests_properties(manual_start_wrong_order PROPERTIES
    PASS_REGULAR_EXPRESSION "hello.s:3:17: error: 'serial_init' is imported, but nothing exports it")
add_test(NAME manual_start_listing
    COMMAND ${CMAKE_COMMAND} -DCA69=$<TARGET_FILE:ca69> -DSOURCE=serial.s
            -DEXPECTED=serial.lst -DOUT=${CMAKE_CURRENT_BINARY_DIR}/manual-start-listing
            -P ${CMAKE_CURRENT_SOURCE_DIR}/manual_listing.cmake
    WORKING_DIRECTORY ${start_src})
add_test(NAME manual_ca69_listing
    COMMAND ${CMAKE_COMMAND} -DCA69=$<TARGET_FILE:ca69> -DSOURCE=listing.s
            -DEXPECTED=listing.lst -DOUT=${CMAKE_CURRENT_BINARY_DIR}/manual-listing
            -P ${CMAKE_CURRENT_SOURCE_DIR}/manual_listing.cmake
    WORKING_DIRECTORY ${MANUAL_DIR}/examples/ca69)
add_test(NAME manual_ca69_listing_expansions
    COMMAND ${CMAKE_COMMAND} -DCA69=$<TARGET_FILE:ca69> -DSOURCE=listing.s
            -DEXPECTED=listing-expansions.lst -DOPTIONS=--list-expansions
            -DOUT=${CMAKE_CURRENT_BINARY_DIR}/manual-listing-expansions
            -P ${CMAKE_CURRENT_SOURCE_DIR}/manual_listing.cmake
    WORKING_DIRECTORY ${MANUAL_DIR}/examples/ca69)

# ld69 reports errors in its configuration (-C) at their position.
add_test(NAME ld69_config_error COMMAND ld69 -C ${CMAKE_CURRENT_SOURCE_DIR}/data/bad.cfg in.o)
set_tests_properties(ld69_config_error PROPERTIES
    PASS_REGULAR_EXPRESSION "bad.cfg:5:18: error: there is no memory area 'RAM'")
add_test(NAME ld69_no_config COMMAND ld69 in.o)
set_tests_properties(ld69_no_config PROPERTIES
    PASS_REGULAR_EXPRESSION "no linker configuration")
add_test(NAME ca69_no_input COMMAND ca69)
set_tests_properties(ca69_no_input PROPERTIES WILL_FAIL TRUE)

# --dump-tokens prints one line per token.
add_test(NAME ca69_dump_tokens
    COMMAND ca69 --dump-tokens ${CMAKE_CURRENT_SOURCE_DIR}/data/tokens.s)
set_tests_properties(ca69_dump_tokens PROPERTIES
    PASS_REGULAR_EXPRESSION "1:1 identifier 'start'\r?\n1:6 ':'\r?\n1:9 identifier 'leax'\r?\n1:14 identifier 'table'\r?\n1:19 ','")
add_test(NAME ca69_dump_tokens_missing_file COMMAND ca69 --dump-tokens no-such-file.s)
set_tests_properties(ca69_dump_tokens_missing_file PROPERTIES WILL_FAIL TRUE)

# --dump-code prints "line: address bytes" for each statement.
add_test(NAME ca69_dump_code
    COMMAND ca69 --dump-code ${CMAKE_CURRENT_SOURCE_DIR}/data/basic.s)
set_tests_properties(ca69_dump_code PROPERTIES
    PASS_REGULAR_EXPRESSION "^3: CODE 0000 86 12\r?\n4: CODE 0002 96 34\r?\n5: CODE 0004 be \\.\\. \\.\\.\r?\n6: CODE 0007 10 3f\r?\n7: CODE 0009 12\r?\n$")
# ... and the length of reserved space, which has no bytes to print.
add_test(NAME ca69_dump_code_reserved
    COMMAND ca69 --dump-code ${CMAKE_CURRENT_SOURCE_DIR}/link/reserve.s)
set_tests_properties(ca69_dump_code_reserved PROPERTIES
    PASS_REGULAR_EXPRESSION "\n18: DATA 0000 \\(3 bytes uninitialized\\)\r?\n19: DATA 0003 \\.\\. ")
# ... and in an .org region, addresses rather than offsets.
add_test(NAME ca69_dump_code_org
    COMMAND ca69 --dump-code ${CMAKE_CURRENT_SOURCE_DIR}/link/org.s)
set_tests_properties(ca69_dump_code_org PROPERTIES
    PASS_REGULAR_EXPRESSION "\n14: CODE 0012 20 ec\r?\n18: CODE 0400 86 03\r?\n.*\n28: CODE 0023 b7 ff 00\r?\n")
add_test(NAME ca69_assembly_error COMMAND ca69 ${CMAKE_CURRENT_SOURCE_DIR}/data/error.s)
set_tests_properties(ca69_assembly_error PROPERTIES
    PASS_REGULAR_EXPRESSION "error.s:2:14: error: value 256 doesn't fit in 8 bits")

# .include and .incbin: files next to the including file, then -I.
set(INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/data/include)
add_test(NAME ca69_include
    COMMAND ca69 --dump-code -I ${INCLUDE_DIR}/other ${INCLUDE_DIR}/main.s)
set_tests_properties(ca69_include PROPERTIES
    PASS_REGULAR_EXPRESSION "^3: CODE 0000 86 42\r?\n4: CODE 0002 01 02 03 04\r?\n5: CODE 0006 02 03\r?\n6: CODE 0008 04\r?\n2: CODE 0009 10 3f\r?\n2: CODE 000B 11 3f\r?\n5: CODE 000D 3f\r?\n8: CODE 000E 12\r?\n$")
add_test(NAME ca69_include_needs_dir COMMAND ca69 --dump-code ${INCLUDE_DIR}/main.s)
set_tests_properties(ca69_include_needs_dir PROPERTIES
    PASS_REGULAR_EXPRESSION "inc/nested.inc:4:18: error: include file 'other.inc' not found")
# Errors in errors.s, one test per message.
function(ca69_include_error name regex)
    add_test(NAME ca69_include_${name} COMMAND ca69 --dump-code ${INCLUDE_DIR}/errors.s)
    set_tests_properties(ca69_include_${name} PROPERTIES PASS_REGULAR_EXPRESSION "${regex}")
endfunction()
ca69_include_error(missing "errors.s:2:18: error: include file 'nope.inc' not found")
ca69_include_error(incbin_start
    "errors.s:3:34: error: the start must be from 0 to 4 \\(the file has 4 bytes\\), not 5")
ca69_include_error(incbin_size
    "errors.s:4:37: error: the size must be from 0 to 3 \\(the file has 4 bytes\\), not 4")
ca69_include_error(error_inside "inc/bad.inc:2:14: error: value 300 doesn't fit in 8 bits")
ca69_include_error(trailing "errors.s:6:33: error: expected end of line")
ca69_include_error(recursive "inc/self.inc:2:18: error: includes are nested more than 32 deep")
ca69_include_error(incbin_missing "errors.s:8:17: error: file 'missing.bin' not found")
# -I is for .include, --bin-include-dir for .incbin (as in ca65).
add_test(NAME ca69_bin_include_dir
    COMMAND ca69 --dump-code --bin-include-dir ${INCLUDE_DIR}/other ${INCLUDE_DIR}/bin.s)
set_tests_properties(ca69_bin_include_dir PROPERTIES
    PASS_REGULAR_EXPRESSION "^2: CODE 0000 5a a5 01\r?\n$")
add_test(NAME ca69_incbin_not_in_include_dir
    COMMAND ca69 --dump-code -I ${INCLUDE_DIR}/other ${INCLUDE_DIR}/bin.s)
set_tests_properties(ca69_incbin_not_in_include_dir PROPERTIES
    PASS_REGULAR_EXPRESSION "bin.s:2:10: error: file 'other.bin' not found")
add_test(NAME ca69_include_not_in_bin_include_dir
    COMMAND ca69 --dump-code --bin-include-dir ${INCLUDE_DIR}/other ${INCLUDE_DIR}/main.s)
set_tests_properties(ca69_include_not_in_bin_include_dir PROPERTIES
    PASS_REGULAR_EXPRESSION "inc/nested.inc:4:18: error: include file 'other.inc' not found")
add_test(NAME ca69_bin_include_dir_needs_value COMMAND ca69 ${INCLUDE_DIR}/bin.s --bin-include-dir)
set_tests_properties(ca69_bin_include_dir_needs_value PROPERTIES
    PASS_REGULAR_EXPRESSION "--bin-include-dir needs a directory")
add_test(NAME ca69_include_dir_needs_value COMMAND ca69 ${INCLUDE_DIR}/main.s -I)
set_tests_properties(ca69_include_dir_needs_value PROPERTIES
    PASS_REGULAR_EXPRESSION "-I needs a directory")

# Conditionals: an include guard, -D, .out; and conditionals must end in
# the file they start in.
add_test(NAME ca69_conditionals
    COMMAND ca69 --dump-code -D DEBUG=1 -D LEVEL ${INCLUDE_DIR}/cond.s)
set_tests_properties(ca69_conditionals PROPERTIES
    PASS_REGULAR_EXPRESSION "^debug build\r?\n4: CODE 0000 3f\r?\n6: CODE 0001 12\r?\n9: CODE 0002 00\r?\n$")
add_test(NAME ca69_cond_open_in_include COMMAND ca69 ${INCLUDE_DIR}/cond-errors.s)
set_tests_properties(ca69_cond_open_in_include PROPERTIES
    PASS_REGULAR_EXPRESSION "inc/open.inc:2:9: error: '.if' has no '.endif' in this file")
add_test(NAME ca69_cond_closed_in_include COMMAND ca69 ${INCLUDE_DIR}/cond-errors.s)
set_tests_properties(ca69_cond_closed_in_include PROPERTIES
    PASS_REGULAR_EXPRESSION "inc/close.inc:2:9: error: '.endif' without '.if' in this file")
add_test(NAME ca69_define_invalid COMMAND ca69 -D 1X=2 ${INCLUDE_DIR}/cond.s)
set_tests_properties(ca69_define_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid definition '1X=2' \\(use NAME or NAME=VALUE\\)")
add_test(NAME ca69_define_value COMMAND ca69 --dump-code -DDEBUG=0 -D LEVEL=0x2A ${INCLUDE_DIR}/cond.s)
set_tests_properties(ca69_define_value PROPERTIES
    PASS_REGULAR_EXPRESSION "^4: CODE 0000 3f\r?\n9: CODE 0001 2a\r?\n$")

# A macro defined in an included file, with an .include in its body.
add_test(NAME ca69_macros COMMAND ca69 --dump-code ${INCLUDE_DIR}/macro.s)
set_tests_properties(ca69_macros PROPERTIES
    PASS_REGULAR_EXPRESSION "^6: CODE 0000 86 42\r?\n$")

# --feature lt_gt_bytes, as .feature.
add_test(NAME ca69_feature_option
    COMMAND ca69 --feature lt_gt_bytes --dump-code ${CMAKE_CURRENT_SOURCE_DIR}/data/feature.s)
set_tests_properties(ca69_feature_option PROPERTIES
    PASS_REGULAR_EXPRESSION "^2: CODE 0000 86 34\r?\n$")
# -i and a --feature that changes how text is read, in --dump-code and --dump-tokens.
add_test(NAME ca69_text_options
    COMMAND ca69 -i --feature string_escapes --dump-code
            ${CMAKE_CURRENT_SOURCE_DIR}/data/text-options.s)
set_tests_properties(ca69_text_options PROPERTIES
    PASS_REGULAR_EXPRESSION "^3: CODE 0000 01 41\r?\n$")
add_test(NAME ca69_text_options_tokens
    COMMAND ca69 --ignore-case --feature string_escapes --dump-tokens
            ${CMAKE_CURRENT_SOURCE_DIR}/data/text-options.s)
set_tests_properties(ca69_text_options_tokens PROPERTIES
    PASS_REGULAR_EXPRESSION "2:1 identifier 'LO'.*3:21 string \"A\"")
add_test(NAME ca69_feature_unknown COMMAND ca69 --feature labels_without_colons x.s)
set_tests_properties(ca69_feature_unknown PROPERTIES
    PASS_REGULAR_EXPRESSION "ca69 has no feature 'labels_without_colons'")

# --cpu selects the 6309.
add_test(NAME ca69_cpu_6309
    COMMAND ca69 --cpu 6309 --dump-code ${CMAKE_CURRENT_SOURCE_DIR}/data/6309.s)
set_tests_properties(ca69_cpu_6309 PROPERTIES
    PASS_REGULAR_EXPRESSION "^2: CODE 0000 cd 12 34 56 78\r?\n$")
add_test(NAME ca69_cpu_6809_rejects_6309
    COMMAND ca69 --cpu 6809 ${CMAKE_CURRENT_SOURCE_DIR}/data/6309.s)
set_tests_properties(ca69_cpu_6809_rejects_6309 PROPERTIES
    PASS_REGULAR_EXPRESSION "6309.s:2:9: error: 'ldq' is a 6309 instruction")
add_test(NAME ca69_cpu_unknown COMMAND ca69 --cpu 6502 ${CMAKE_CURRENT_SOURCE_DIR}/data/6309.s)
set_tests_properties(ca69_cpu_unknown PROPERTIES
    PASS_REGULAR_EXPRESSION "--cpu needs 6809 or 6309")

# -A: each .org starts a block, placed at its address by the configuration
# that --ld-config writes. The sources are copied into the build tree, so
# the configuration names them as given (cmake takes -A as its own option,
# so the tests run through it use --absolute). The images are lwasm's for the
# same program, written at its addresses (tests/data/absolute/README.md).
set(ABS_TEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/absolute)
foreach(f blocks.s blocks.inc errors.s code-first.s same.s)
    configure_file(data/absolute/${f} ${ABS_TEST_DIR}/${f} COPYONLY)
endforeach()
set(ABS_DATA ${CMAKE_CURRENT_SOURCE_DIR}/data/absolute)
# absolute_test(<name> <expected-file> <command> [args...] [THEN ...]), as
# ca69_output_test, in ABS_TEST_DIR, with the expected file in data/absolute.
function(absolute_test name expected)
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${ABS_DATA}/${expected} ${ARGN}
        WORKING_DIRECTORY ${ABS_TEST_DIR})
endfunction()
absolute_test(ca69_absolute_blocks blocks.code
    $<TARGET_FILE:ca69> --absolute --dump-code blocks.s)
absolute_test(ca69_absolute_ld_config blocks.cfg
    ${CMAKE_COMMAND} -E rm -f blocks.o blocks.cfg
    THEN $<TARGET_FILE:ca69> --absolute --ld-config blocks.cfg blocks.s
    THEN ${CMAKE_COMMAND} -E cat blocks.cfg)
# The configuration links the blocks in each format: a raw image with the
# gaps filled, and S-records and Intel HEX of the initialized bytes. The
# other formats and fill are made from it as cl69 -A makes them.
set(ABS_FORMAT ${CMAKE_CURRENT_SOURCE_DIR}/absolute_format.cmake)
foreach(case "bin;bin;$00;blocks.bin" "fill;bin;$EA;blocks-fill.bin"
             "srec;srec;$00;blocks.s19" "ihex;ihex;$00;blocks.hex")
    list(GET case 0 name)
    list(GET case 1 format)
    list(GET case 2 fill)
    list(GET case 3 image)
    absolute_test(ca69_absolute_link_${name} ../empty.out
        ${CMAKE_COMMAND} -E rm -f link-${name}.o link-${name}.cfg link-${name}.out
        THEN $<TARGET_FILE:ca69> --absolute -o link-${name}.o --ld-config link-${name}.cfg blocks.s
        THEN ${CMAKE_COMMAND} -DIN=link-${name}.cfg -DOUT=link-${name}-${format}.cfg
             -DFORMAT=${format} -DFILL=${fill} -P ${ABS_FORMAT}
        THEN $<TARGET_FILE:ld69> --config link-${name}-${format}.cfg -o link-${name}.out
             link-${name}.o
        THEN ${CMAKE_COMMAND} -E compare_files link-${name}.out ${ABS_DATA}/${image})
endforeach()
# A second block at an address gets a name of its own; an empty block
# isn't in the object or the configuration.
absolute_test(ca69_absolute_same_address same.code
    $<TARGET_FILE:ca69> --absolute --dump-code same.s)
add_test(NAME ca69_absolute_errors COMMAND ca69 -A errors.s WORKING_DIRECTORY ${ABS_TEST_DIR})
set_tests_properties(ca69_absolute_errors PROPERTIES
    PASS_REGULAR_EXPRESSION "^errors.s:2:1: error: a label before the first '\\.org' \\(with -A, a block starts at each '\\.org', which gives its address\\)\r?
errors.s:8:9: error: '\\.segment' can't be used with -A, where each '\\.org' starts a segment of its own\r?
errors.s:9:9: error: '\\.reloc' can't be used with -A, [^\n]*\r?
errors.s:10:9: error: '\\.data' can't be used with -A, [^\n]*\r?
errors.s:6:9: error: block [$]1004-[$]1004 overlaps block [$]1000-[$]1007\r?
errors.s:4:9: note: block [$]1000-[$]1007 starts here\r?
$")
add_test(NAME ca69_absolute_code_first COMMAND ca69 -A code-first.s
    WORKING_DIRECTORY ${ABS_TEST_DIR})
set_tests_properties(ca69_absolute_code_first PROPERTIES
    PASS_REGULAR_EXPRESSION "^code-first.s:2:9: error: code before the first '\\.org' [^\n]*\r?\n$")
add_test(NAME ca69_absolute_with_dialect COMMAND ca69 -A --dialect as9 same.s
    WORKING_DIRECTORY ${ABS_TEST_DIR})
set_tests_properties(ca69_absolute_with_dialect PROPERTIES
    PASS_REGULAR_EXPRESSION "-A can't be used with --dialect")

# Object files: ca69 writes them and od69 prints them. The sources are
# copied into the build tree and named relative to it, so the names that
# od69 prints don't depend on where the tree is.
# ca69_output_test(<name> <expected-file> <command> [args...] [THEN ...])
# runs the commands there (see run_and_compare.cmake).
set(OBJ_TEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/objects)
foreach(f object.s basic.s error.s scopes.s)
    configure_file(data/${f} ${OBJ_TEST_DIR}/${f} COPYONLY)
endforeach()
function(ca69_output_test name expected)
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/${expected} ${ARGN}
        WORKING_DIRECTORY ${OBJ_TEST_DIR})
endfunction()

ca69_output_test(ca69_object_default_name object.od69
    ${CMAKE_COMMAND} -E rm -f object.o
    THEN $<TARGET_FILE:ca69> object.s
    THEN $<TARGET_FILE:od69> object.o)
ca69_output_test(ca69_object_output_option object.od69
    $<TARGET_FILE:ca69> -o explicit.o object.s
    THEN $<TARGET_FILE:od69> explicit.o)
# No object file is written after an error.
ca69_output_test(ca69_object_not_written_after_error empty.out
    ${CMAKE_COMMAND} -E rm -f error.o
    THEN FAILS $<TARGET_FILE:ca69> error.s
    THEN FAILS $<TARGET_FILE:od69> error.o)
# Scopes: exports by name alone, one import for a name imported in two
# scopes, and the debug information (-g): scopes, lines and symbols.
ca69_output_test(ca69_object_scopes scopes.od69
    $<TARGET_FILE:ca69> -g scopes.s
    THEN $<TARGET_FILE:od69> scopes.o)
ca69_output_test(od69_two_files od69-two.out
    $<TARGET_FILE:ca69> -o two-1.o object.s
    THEN $<TARGET_FILE:ca69> -o two-2.o basic.s
    THEN $<TARGET_FILE:od69> two-1.o two-2.o)

# Libraries: ar69 makes and changes them, od69 prints them. The objects
# are assembled once (the fixture ar69), in the build tree, and each test
# makes its own library from them.
set(AR69_TEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/ar69)
foreach(f putc.s puts.s new/puts.s alt.s none.s)
    configure_file(data/ar69/${f} ${AR69_TEST_DIR}/${f} COPYONLY)
endforeach()
# ar69_output_test(<name> <expected-file> <command> [args...] [THEN ...]),
# as ca69_output_test, in AR69_TEST_DIR, with the expected file in
# data/ar69.
function(ar69_output_test name expected)
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/ar69/${expected} ${ARGN}
        WORKING_DIRECTORY ${AR69_TEST_DIR})
    set_tests_properties(${name} PROPERTIES FIXTURES_REQUIRED ar69)
endfunction()
# The fixture also makes two libraries for the message tests: test.lib,
# which they only read, and missing.lib, for d.
add_test(NAME ar69_objects
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
            $<TARGET_FILE:ca69> putc.s
            THEN $<TARGET_FILE:ca69> puts.s
            THEN $<TARGET_FILE:ca69> -o new/puts.o new/puts.s
            THEN $<TARGET_FILE:ca69> alt.s
            THEN $<TARGET_FILE:ca69> none.s
            THEN ${CMAKE_COMMAND} -E rm -f test.lib missing.lib
            THEN $<TARGET_FILE:ar69> r test.lib putc.o puts.o
            THEN $<TARGET_FILE:ar69> r missing.lib putc.o
    WORKING_DIRECTORY ${AR69_TEST_DIR})
set_tests_properties(ar69_objects PROPERTIES FIXTURES_SETUP ar69)
# t lists the members in library order (the order of r).
ar69_output_test(ar69_list ar69-list.out
    ${CMAKE_COMMAND} -E rm -f list.lib
    THEN $<TARGET_FILE:ar69> r list.lib puts.o putc.o none.o
    THEN $<TARGET_FILE:ar69> t list.lib)
# v (before the operation, or as its second letter) adds their sizes.
ar69_output_test(ar69_list_verbose ar69-list-verbose.out
    ${CMAKE_COMMAND} -E rm -f verbose.lib
    THEN $<TARGET_FILE:ar69> r verbose.lib puts.o putc.o none.o
    THEN $<TARGET_FILE:ar69> v t verbose.lib)
ar69_output_test(ar69_list_tv ar69-list-verbose.out
    ${CMAKE_COMMAND} -E rm -f tv.lib
    THEN $<TARGET_FILE:ar69> r tv.lib puts.o putc.o none.o
    THEN $<TARGET_FILE:ar69> tv tv.lib)
# r says that it makes the library with v; with v v, it lists each
# member's exports.
ar69_output_test(ar69_add_verbose ar69-add-verbose.out
    ${CMAKE_COMMAND} -E rm -f added.lib
    THEN $<TARGET_FILE:ar69> v v r added.lib puts.o putc.o none.o)
# od69 prints the index, then each member.
ar69_output_test(od69_library od69-library.out
    ${CMAKE_COMMAND} -E rm -f dump.lib
    THEN $<TARGET_FILE:ar69> r dump.lib puts.o putc.o none.o
    THEN $<TARGET_FILE:od69> dump.lib)
# r replaces a member of the same name (the part of the file name after
# its directories) in its place; the same name twice leaves the last.
ar69_output_test(ar69_replace ar69-replace.out
    ${CMAKE_COMMAND} -E rm -f replace.lib
    THEN $<TARGET_FILE:ar69> r replace.lib puts.o putc.o
    THEN $<TARGET_FILE:ar69> r replace.lib none.o new/puts.o
    THEN $<TARGET_FILE:ar69> r replace.lib putc.o putc.o
    THEN $<TARGET_FILE:od69> replace.lib)
# d deletes members; x writes a member, byte for byte, to the file named.
ar69_output_test(ar69_delete_extract ar69-delete.out
    ${CMAKE_COMMAND} -E rm -f delete.lib
    THEN $<TARGET_FILE:ar69> r delete.lib puts.o putc.o none.o
    THEN $<TARGET_FILE:ar69> d delete.lib puts.o none.o
    THEN $<TARGET_FILE:ar69> x delete.lib out/putc.o
    THEN ${CMAKE_COMMAND} -E compare_files out/putc.o putc.o
    THEN $<TARGET_FILE:ar69> t delete.lib)
# The same inputs always make the same library (there are no times in it).
ar69_output_test(ar69_reproducible ../empty.out
    ${CMAKE_COMMAND} -E rm -f same-1.lib same-2.lib
    THEN $<TARGET_FILE:ar69> r same-1.lib puts.o putc.o
    THEN $<TARGET_FILE:ar69> r same-2.lib puts.o
    THEN $<TARGET_FILE:ar69> r same-2.lib putc.o
    THEN ${CMAKE_COMMAND} -E compare_files same-1.lib same-2.lib)
file(MAKE_DIRECTORY ${AR69_TEST_DIR}/out)
# ar69_message_test(<name> <regex> <command> [args...]): the command prints
# a message matching the regex.
function(ar69_message_test name regex)
    add_test(NAME ${name} COMMAND ${ARGN} WORKING_DIRECTORY ${AR69_TEST_DIR})
    set_tests_properties(${name} PROPERTIES FIXTURES_REQUIRED ar69
        PASS_REGULAR_EXPRESSION "${regex}")
endfunction()
ar69_message_test(ar69_duplicate_export
    "ar69: warning: export 'putc' of member 'putc.o' in library 'dup.lib' is duplicated in member 'alt.o'"
    $<TARGET_FILE:ar69> r dup.lib putc.o alt.o)
ar69_message_test(ar69_delete_missing
    "ar69: warning: member 'getc.o' not found in library 'missing.lib'"
    $<TARGET_FILE:ar69> d missing.lib getc.o)
ar69_message_test(ar69_not_an_object
    "ar69: error: putc.s: not a valid object file: it doesn't start with the ca69 object file header"
    $<TARGET_FILE:ar69> r bad.lib putc.s)
ar69_message_test(ar69_not_a_library
    "ar69: error: putc.o: not a valid library: it doesn't start with the ca69 library header"
    $<TARGET_FILE:ar69> t putc.o)
ar69_message_test(ar69_no_library
    "ar69: error: library 'nothing.lib' does not exist"
    $<TARGET_FILE:ar69> t nothing.lib)
ar69_message_test(ar69_extract_missing
    "ar69: error: member 'getc.o' not found in library 'test.lib'"
    $<TARGET_FILE:ar69> x test.lib getc.o)
ar69_message_test(ar69_no_files "ar69: error: no object files to add"
    $<TARGET_FILE:ar69> r test.lib)
ar69_message_test(ar69_unknown_operation "ar69: error: unknown operation 'q'"
    $<TARGET_FILE:ar69> q test.lib)
add_test(NAME ar69_version COMMAND ar69 --version)
set_tests_properties(ar69_version PROPERTIES
    PASS_REGULAR_EXPRESSION "^ar69 ${PROJECT_VERSION}\r?\n$")

# Listings (-l). The expected files are configured with the version that
# the listing's first line shows, and the sources copied, so the listing
# names them as the tests do.
set(LIST_TEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/listing)
foreach(f listing.s listing.inc expand.s bytes.s errors.s off.s pages.s dialect.asm)
    configure_file(data/listing/${f} ${LIST_TEST_DIR}/${f} COPYONLY)
endforeach()
foreach(f listing expand expand-lines bytes pages dialect)
    configure_file(data/listing/${f}.lst.in ${LIST_TEST_DIR}/expected/${f}.lst @ONLY)
endforeach()
# ca69_listing_test(<name> <expected> <option> <ca69 args...>): assemble
# with `<option> <name>.lst` (-l or --listing) and compare the listing
# with expected/<expected>.lst.
function(ca69_listing_test name expected option)
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${LIST_TEST_DIR}/expected/${expected}.lst
                ${CMAKE_COMMAND} -E rm -f ${name}.lst
                THEN $<TARGET_FILE:ca69> -o ${name}.o ${option} ${name}.lst ${ARGN}
                THEN ${CMAKE_COMMAND} -E cat ${name}.lst
        WORKING_DIRECTORY ${LIST_TEST_DIR})
endfunction()
ca69_listing_test(ca69_listing listing -l listing.s)
ca69_listing_test(ca69_listing_long_option listing --listing listing.s)
ca69_listing_test(ca69_listing_macros expand -l expand.s)
ca69_listing_test(ca69_listing_expansions expand-lines -l --list-expansions expand.s)
ca69_listing_test(ca69_listing_bytes_option bytes -l --list-bytes 4 bytes.s)
ca69_listing_test(ca69_listing_pages pages -l --pagelength 100 pages.s)
# A translated source (ca69 --dialect) is listed as translated.
ca69_listing_test(ca69_listing_dialect dialect -l --dialect as9 dialect.asm)
# No listing is written after an error.
add_test(NAME ca69_listing_not_written_after_error
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
            ${CMAKE_COMMAND} -E rm -f errors.lst
            THEN FAILS $<TARGET_FILE:ca69> -o errors.o -l errors.lst errors.s
            THEN FAILS ${CMAKE_COMMAND} -E cat errors.lst
    WORKING_DIRECTORY ${LIST_TEST_DIR})
# Errors in errors.s, one test per message.
function(ca69_listing_error name regex)
    add_test(NAME ca69_listing_${name}
        COMMAND ca69 -o ${LIST_TEST_DIR}/errors.o -l ${LIST_TEST_DIR}/errors.lst
                ${LIST_TEST_DIR}/errors.s)
    set_tests_properties(ca69_listing_${name} PROPERTIES PASS_REGULAR_EXPRESSION "${regex}")
endfunction()
ca69_listing_error(underflow "errors.s:3:2: error: '.list off' when the listing is already off")
ca69_listing_error(bytes_low
    "errors.s:4:13: error: the byte count must be from 4 to 255 \\(or 'unlimited'\\), not 3")
ca69_listing_error(bytes_high "errors.s:5:13: error: the byte count must be from 4 to 255")
ca69_listing_error(list_argument "errors.s:6:8: error: expected 'on', 'off', '\\+' or '-', found")
# Without -l, .list is checked, but its counter isn't (as in ca65).
add_test(NAME ca69_list_without_listing
    COMMAND ca69 -o ${LIST_TEST_DIR}/off.o ${LIST_TEST_DIR}/off.s)
add_test(NAME ca69_list_bytes_option_range COMMAND ca69 --list-bytes 3 -l x.lst x.s)
set_tests_properties(ca69_list_bytes_option_range PROPERTIES
    PASS_REGULAR_EXPRESSION "--list-bytes needs a number from 4 to 255, or 0 for no limit")
add_test(NAME ca69_pagelength_option_range COMMAND ca69 --pagelength 128 -l x.lst x.s)
set_tests_properties(ca69_pagelength_option_range PROPERTIES
    PASS_REGULAR_EXPRESSION "--pagelength needs a number from 32 to 127, or -1 for no pages")
add_test(NAME ca69_listing_needs_value COMMAND ca69 ${LIST_TEST_DIR}/bytes.s -l)
set_tests_properties(ca69_listing_needs_value PROPERTIES
    PASS_REGULAR_EXPRESSION "-l needs a file name")

# ld69 links objects into raw binary images (tests/link/*.bin, checked by
# hand and against lwasm).
set(LINK_TEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/link)
foreach(f one.s one.cfg small.cfg two-main.s two-lib.s two.cfg data.s data.cfg reserve.s reserve.cfg
        org.s org.cfg direct-main.s direct-lib.s direct.cfg direct-checks.s direct-checks-abs.s
        direct-cross.cfg assert.s assert.cfg assert-moved.cfg setdp.s setdp.cfg setdp-moved.cfg
        hex.s hex-srec.cfg hex-ihex.cfg hex-flex.cfg flex.s flex.cfg map-a.s map-b.s map.cfg
        unused-export.s unused-zero.s unused-export.cfg scopes.s scopes.cfg run.s run.cfg)
    configure_file(link/${f} ${LINK_TEST_DIR}/${f} COPYONLY)
endforeach()
# (cmake takes "-C" as its own option even after -P, so the tests use
# ld69's --config.)
function(ld69_link_test name)
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out ${ARGN}
        WORKING_DIRECTORY ${LINK_TEST_DIR})
endfunction()

ld69_link_test(ld69_link_one
    ${CMAKE_COMMAND} -E rm -f one.o one.bin
    THEN $<TARGET_FILE:ca69> one.s
    THEN $<TARGET_FILE:ld69> --config one.cfg -o one.bin one.o
    THEN ${CMAKE_COMMAND} -E compare_files one.bin ${CMAKE_CURRENT_SOURCE_DIR}/link/one.bin)
# Without -o, the output file is a.out.
ld69_link_test(ld69_default_output
    ${CMAKE_COMMAND} -E rm -f a.out
    THEN $<TARGET_FILE:ca69> -o default.o one.s
    THEN $<TARGET_FILE:ld69> --config one.cfg default.o
    THEN ${CMAKE_COMMAND} -E compare_files a.out ${CMAKE_CURRENT_SOURCE_DIR}/link/one.bin)
# Two modules that import each other's symbols and the configuration's.
ld69_link_test(ld69_link_two
    ${CMAKE_COMMAND} -E rm -f two-main.o two-lib.o two.bin
    THEN $<TARGET_FILE:ca69> two-main.s
    THEN $<TARGET_FILE:ca69> two-lib.s
    THEN $<TARGET_FILE:ld69> --config two.cfg -o two.bin two-main.o two-lib.o
    THEN ${CMAKE_COMMAND} -E compare_files two.bin ${CMAKE_CURRENT_SOURCE_DIR}/link/two.bin)
# Data directives whose values ld69 fills in.
ld69_link_test(ld69_link_data
    ${CMAKE_COMMAND} -E rm -f data.o data.bin
    THEN $<TARGET_FILE:ca69> data.s
    THEN $<TARGET_FILE:ld69> --config data.cfg -o data.bin data.o
    THEN ${CMAKE_COMMAND} -E compare_files data.bin ${CMAKE_CURRENT_SOURCE_DIR}/link/data.bin)
# Reserved space, alignment and a bss segment.
ld69_link_test(ld69_link_reserve
    ${CMAKE_COMMAND} -E rm -f reserve.o reserve.bin
    THEN $<TARGET_FILE:ca69> reserve.s
    THEN $<TARGET_FILE:ld69> --config reserve.cfg -o reserve.bin reserve.o
    THEN ${CMAKE_COMMAND} -E compare_files reserve.bin ${CMAKE_CURRENT_SOURCE_DIR}/link/reserve.bin)
# Code assembled with .org for RAM, kept in ROM; branches between the two.
ld69_link_test(ld69_link_org
    ${CMAKE_COMMAND} -E rm -f org.o org.bin
    THEN $<TARGET_FILE:ca69> org.s
    THEN $<TARGET_FILE:ld69> --config org.cfg -o org.bin org.o
    THEN ${CMAKE_COMMAND} -E compare_files org.bin ${CMAKE_CURRENT_SOURCE_DIR}/link/org.bin)
# Direct page variables shared between modules, with direct addressing.
ld69_link_test(ld69_link_direct
    ${CMAKE_COMMAND} -E rm -f direct-main.o direct-lib.o direct.bin
    THEN $<TARGET_FILE:ca69> direct-main.s
    THEN $<TARGET_FILE:ca69> direct-lib.s
    THEN $<TARGET_FILE:ld69> --config direct.cfg -o direct.bin direct-main.o direct-lib.o
    THEN ${CMAKE_COMMAND} -E compare_files direct.bin ${CMAKE_CURRENT_SOURCE_DIR}/link/direct.bin)
# Address-size checks. The fixture assembles direct-checks.s with its
# DPVARS segment direct, and again (direct-checks-abs.s) absolute, and
# links the first, which only warns; the tests that follow check ld69's
# messages. (cmake would take ca69's -D as its own option, as with -C.)
ld69_link_test(ld69_direct_checks_setup
    $<TARGET_FILE:ca69> direct-lib.s
    THEN $<TARGET_FILE:ca69> direct-checks.s
    THEN $<TARGET_FILE:ca69> direct-checks-abs.s
    THEN $<TARGET_FILE:ld69> --config direct.cfg -o direct-checks.bin direct-checks.o
         direct-lib.o)
set_tests_properties(ld69_direct_checks_setup PROPERTIES FIXTURES_SETUP direct_checks)
# A direct import of an absolute export.
add_test(NAME ld69_direct_import_of_absolute
    COMMAND ld69 --config direct.cfg -o direct-checks.bin direct-checks.o direct-lib.o
    WORKING_DIRECTORY ${LINK_TEST_DIR})
set_tests_properties(ld69_direct_import_of_absolute PROPERTIES
    FIXTURES_REQUIRED direct_checks
    PASS_REGULAR_EXPRESSION
    "direct-checks.s:3:19: warning: 'clear' is imported as direct, but direct-lib.o defines it as absolute")
# Objects that disagree about a segment's address size.
add_test(NAME ld69_direct_segment_mismatch
    COMMAND ld69 --config direct.cfg -o direct-checks.bin direct-lib.o direct-checks-abs.o
    WORKING_DIRECTORY ${LINK_TEST_DIR})
set_tests_properties(ld69_direct_segment_mismatch PROPERTIES
    FIXTURES_REQUIRED direct_checks
    PASS_REGULAR_EXPRESSION
    "direct-checks-abs.o: segment 'DPVARS' is absolute, but it's direct in direct-lib.o")
# A direct segment that crosses a page.
add_test(NAME ld69_direct_page_crossing
    COMMAND ld69 --config direct-cross.cfg -o direct-checks.bin direct-checks.o direct-lib.o
    WORKING_DIRECTORY ${LINK_TEST_DIR})
set_tests_properties(ld69_direct_page_crossing PROPERTIES
    FIXTURES_REQUIRED direct_checks
    PASS_REGULAR_EXPRESSION
    "direct-cross.cfg:7:5: error: direct segment 'DPVARS' \\(\\$00FC-\\$0100\\) crosses a page boundary")
# ld69_link_direct writes direct-lib.o too: keep it from running at the same time.
set_tests_properties(ld69_link_direct ld69_direct_checks_setup ld69_direct_import_of_absolute
    ld69_direct_segment_mismatch ld69_direct_page_crossing PROPERTIES RESOURCE_LOCK direct-lib.o)
# Assertions: assert.cfg satisfies them, silently; with assert-moved.cfg,
# a failed error fails the link, and a failed warning is reported too.
ld69_link_test(ld69_assert_setup
    $<TARGET_FILE:ca69> assert.s
    THEN $<TARGET_FILE:ld69> --config assert.cfg -o assert.bin assert.o
    THEN FAILS $<TARGET_FILE:ld69> --config assert-moved.cfg -o assert-moved.bin assert.o)
set_tests_properties(ld69_assert_setup PROPERTIES FIXTURES_SETUP asserts)
add_test(NAME ld69_assert_silent
    COMMAND ld69 --config assert.cfg -o assert.bin assert.o
    WORKING_DIRECTORY ${LINK_TEST_DIR})
set_tests_properties(ld69_assert_silent PROPERTIES
    FIXTURES_REQUIRED asserts
    FAIL_REGULAR_EXPRESSION "error|warning")
add_test(NAME ld69_assert_failures
    COMMAND ld69 --config assert-moved.cfg -o assert-moved.bin assert.o
    WORKING_DIRECTORY ${LINK_TEST_DIR})
set_tests_properties(ld69_assert_failures PROPERTIES
    FIXTURES_REQUIRED asserts
    PASS_REGULAR_EXPRESSION
    "assert.s:6:17: error: start must be at \\$E000\r?\nassert.s:11:17: warning: table isn't page aligned\r?\n$")
# .setdp: a direct segment at $2000, with DP set to match (the image
# checked against lwasm); moved to $3000, page assertions fail.
ld69_link_test(ld69_link_setdp
    ${CMAKE_COMMAND} -E rm -f setdp.o setdp.bin
    THEN $<TARGET_FILE:ca69> setdp.s
    THEN $<TARGET_FILE:ld69> --config setdp.cfg -o setdp.bin setdp.o
    THEN ${CMAKE_COMMAND} -E compare_files setdp.bin ${CMAKE_CURRENT_SOURCE_DIR}/link/setdp.bin
    THEN FAILS $<TARGET_FILE:ld69> --config setdp-moved.cfg -o setdp-moved.bin setdp.o)
set_tests_properties(ld69_link_setdp PROPERTIES FIXTURES_SETUP setdp)
add_test(NAME ld69_setdp_moved
    COMMAND ld69 --config setdp-moved.cfg -o setdp-moved.bin setdp.o
    WORKING_DIRECTORY ${LINK_TEST_DIR})
set_tests_properties(ld69_setdp_moved PROPERTIES
    FIXTURES_REQUIRED setdp
    PASS_REGULAR_EXPRESSION
    "setdp.s:18:18: error: address \\$2003 is not in the direct page of 'DPVARS' \\(\\$3000-\\$30FF\\)\r?\nsetdp.s:21:17: error: address \\$3000 is not in the direct page \\(\\$2000-\\$20FF\\)\r?\n$")
# S-records and Intel HEX: only initialized bytes, in records of up to 16
# (checked by hand and with srec_info).
foreach(fmt srec ihex)
    if(fmt STREQUAL "srec")
        set(ext srec)
    else()
        set(ext hex)
    endif()
    ld69_link_test(ld69_link_${fmt}
        ${CMAKE_COMMAND} -E rm -f hex-${fmt}.o hex.${ext}
        THEN $<TARGET_FILE:ca69> -o hex-${fmt}.o hex.s
        THEN $<TARGET_FILE:ld69> --config hex-${fmt}.cfg -o hex.${ext} hex-${fmt}.o
        THEN ${CMAKE_COMMAND} -E compare_files hex.${ext} ${CMAKE_CURRENT_SOURCE_DIR}/link/hex.${ext})
endforeach()
# ... with an entry point (-e): the S9 record's address, and an Intel HEX
# type 05 record before the end record (checked with srec_info). A symbol
# for S-records, the same address as a number for Intel HEX.
ld69_link_test(ld69_link_entry_srec
    ${CMAKE_COMMAND} -E rm -f hex-entry-srec.o hex-entry.srec
    THEN $<TARGET_FILE:ca69> -o hex-entry-srec.o hex.s
    THEN $<TARGET_FILE:ld69> --config hex-srec.cfg -o hex-entry.srec -e start hex-entry-srec.o
    THEN ${CMAKE_COMMAND} -E compare_files hex-entry.srec
         ${CMAKE_CURRENT_SOURCE_DIR}/link/hex-entry.srec)
set_tests_properties(ld69_link_entry_srec PROPERTIES FIXTURES_SETUP entry)
ld69_link_test(ld69_link_entry_ihex
    ${CMAKE_COMMAND} -E rm -f hex-entry-ihex.o hex-entry.hex
    THEN $<TARGET_FILE:ca69> -o hex-entry-ihex.o hex.s
    THEN $<TARGET_FILE:ld69> --config hex-ihex.cfg -o hex-entry.hex --entry 0xE000
         hex-entry-ihex.o
    THEN ${CMAKE_COMMAND} -E compare_files hex-entry.hex
         ${CMAKE_CURRENT_SOURCE_DIR}/link/hex-entry.hex)
# A FLEX binary: records ($02) of up to 255 bytes for each run of
# initialized bytes, and with -e, the transfer address ($16) last (checked
# by hand, and with flexemu's flex2hex against hex.srec and hex-entry.srec).
ld69_link_test(ld69_link_flex
    ${CMAKE_COMMAND} -E rm -f hex-flex.o hex.cmd
    THEN $<TARGET_FILE:ca69> -o hex-flex.o hex.s
    THEN $<TARGET_FILE:ld69> --config hex-flex.cfg -o hex.cmd hex-flex.o
    THEN ${CMAKE_COMMAND} -E compare_files hex.cmd ${CMAKE_CURRENT_SOURCE_DIR}/link/hex.cmd)
ld69_link_test(ld69_link_entry_flex
    ${CMAKE_COMMAND} -E rm -f hex-entry-flex.o hex-entry.cmd
    THEN $<TARGET_FILE:ca69> -o hex-entry-flex.o hex.s
    THEN $<TARGET_FILE:ld69> --config hex-flex.cfg -o hex-entry.cmd -e start hex-entry-flex.o
    THEN ${CMAKE_COMMAND} -E compare_files hex-entry.cmd
         ${CMAKE_CURRENT_SOURCE_DIR}/link/hex-entry.cmd)
# ... and against ASMB's: flex.s is flex.asm in ca69's syntax, and
# flex.cmd the binary ASMB made from flex.asm (tools/asmbref.py), with
# records of other lengths, compared as memory and transfer address.
ld69_link_test(ld69_link_flex_asmb
    ${CMAKE_COMMAND} -E rm -f flex.o flex-out.cmd
    THEN $<TARGET_FILE:ca69> flex.s
    THEN $<TARGET_FILE:ld69> --config flex.cfg -o flex-out.cmd -e start flex.o
    THEN $<TARGET_FILE:image_compare> flex-out.cmd ${CMAKE_CURRENT_SOURCE_DIR}/link/flex.cmd)
add_test(NAME ld69_entry_invalid COMMAND ld69 --config x.cfg -e 0x10000 x.o)
set_tests_properties(ld69_entry_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION
    "invalid entry point '0x10000' \\(use a symbol, or an address from \\$0000 to \\$FFFF\\)")
add_test(NAME ld69_entry_twice COMMAND ld69 --config x.cfg -e a --entry b x.o)
set_tests_properties(ld69_entry_twice PROPERTIES
    PASS_REGULAR_EXPRESSION "the entry point is given twice")
add_test(NAME ld69_entry_undefined
    COMMAND ld69 --config hex-srec.cfg -o hex-entry-undefined.srec -e nope hex-entry-srec.o
    WORKING_DIRECTORY ${LINK_TEST_DIR})
set_tests_properties(ld69_entry_undefined PROPERTIES
    FIXTURES_REQUIRED entry
    PASS_REGULAR_EXPRESSION "'nope' is imported by -e, but nothing exports it")
# Code and data that load in ROM and run in RAM (run, align_load,
# offset), and its map, with the segments at their run addresses.
ld69_link_test(ld69_link_run
    ${CMAKE_COMMAND} -E rm -f run.o run.bin
    THEN $<TARGET_FILE:ca69> run.s
    THEN $<TARGET_FILE:ld69> --config run.cfg -o run.bin run.o
    THEN ${CMAKE_COMMAND} -E compare_files run.bin ${CMAKE_CURRENT_SOURCE_DIR}/link/run.bin)
add_test(NAME ld69_map_run
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/link/run.map
            ${CMAKE_COMMAND} -E rm -f run-map.o run-map.map
            THEN $<TARGET_FILE:ca69> -o run-map.o run.s
            THEN $<TARGET_FILE:ld69> --config run.cfg -o run-map.bin --mapfile run-map.map
                 run-map.o
            THEN ${CMAKE_COMMAND} -E cat run-map.map
    WORKING_DIRECTORY ${LINK_TEST_DIR})
# Map files (-m, -vm), compared as text (cmake -E cat; see
# run_and_compare.cmake).
foreach(kind map map-verbose)
    if(kind STREQUAL "map")
        set(opts "")
    else()
        set(opts "-vm")
    endif()
    add_test(NAME ld69_${kind}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/link/${kind}.map
                ${CMAKE_COMMAND} -E rm -f ${kind}-a.o ${kind}-b.o ${kind}.map
                THEN $<TARGET_FILE:ca69> map-a.s
                THEN $<TARGET_FILE:ca69> map-b.s
                THEN $<TARGET_FILE:ld69> --config map.cfg -o ${kind}.bin --mapfile ${kind}.map
                     ${opts} map-a.o map-b.o
                THEN ${CMAKE_COMMAND} -E cat ${kind}.map
        WORKING_DIRECTORY ${LINK_TEST_DIR})
    # Both assemble map-a.o and map-b.o.
    set_tests_properties(ld69_${kind} PROPERTIES RESOURCE_LOCK map-objects)
endforeach()
# The label file (-Ln): every export, then the labels of objects assembled
# with -g (map-a.s's; map-b.s is assembled without it).
add_test(NAME ld69_label_file
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/link/labels.lbl
            ${CMAKE_COMMAND} -E rm -f labels-a.o labels-b.o labels.lbl
            THEN $<TARGET_FILE:ca69> -g -o labels-a.o map-a.s
            THEN $<TARGET_FILE:ca69> -o labels-b.o map-b.s
            THEN $<TARGET_FILE:ld69> --config map.cfg -o labels.bin -Ln labels.lbl
                 labels-a.o labels-b.o
            THEN ${CMAKE_COMMAND} -E cat labels.lbl
    WORKING_DIRECTORY ${LINK_TEST_DIR})
# ... with the names of their scopes.
add_test(NAME ld69_label_file_scopes
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/link/scopes.lbl
            ${CMAKE_COMMAND} -E rm -f scopes.o scopes.lbl
            THEN $<TARGET_FILE:ca69> -g scopes.s
            THEN $<TARGET_FILE:ld69> --config scopes.cfg -o scopes.bin -Ln scopes.lbl scopes.o
            THEN ${CMAKE_COMMAND} -E cat scopes.lbl
    WORKING_DIRECTORY ${LINK_TEST_DIR})
# ... in VICE's format: the same labels, with plain names (checked
# against ld65's file for the same labels, which lists them in another
# order and the exported start twice).
add_test(NAME ld69_label_file_vice
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/link/scopes-vice.lbl
            ${CMAKE_COMMAND} -E rm -f scopes-vice.o scopes-vice.lbl
            THEN $<TARGET_FILE:ca69> -g -o scopes-vice.o scopes.s
            THEN $<TARGET_FILE:ld69> --config scopes.cfg -o scopes-vice.bin
                 -Ln scopes-vice.lbl --label-format vice scopes-vice.o
            THEN ${CMAKE_COMMAND} -E cat scopes-vice.lbl
    WORKING_DIRECTORY ${LINK_TEST_DIR})
add_test(NAME ld69_label_format_unknown COMMAND ld69 --config x.cfg --label-format ld65 x.o)
set_tests_properties(ld69_label_format_unknown PROPERTIES
    PASS_REGULAR_EXPRESSION "unknown label-file format 'ld65' \\(use generic or vice\\)")
add_test(NAME ld69_label_file_needs_value COMMAND ld69 --config x.cfg x.o -Ln)
set_tests_properties(ld69_label_file_needs_value PROPERTIES
    PASS_REGULAR_EXPRESSION "-Ln needs a file name")
# The debug file (--dbgfile; tests/link/dbgfile/README.md, which says how
# it was checked against ld65's): a module with -g, one without it, a
# library member with it; a segment that runs elsewhere, a bss segment,
# and two memory areas in one S-record file.
set(DBGFILE_TEST_DIR ${LINK_TEST_DIR}/dbgfile)
foreach(f main.s inc.s ext.s putc.s blob.bin dbgfile.cfg)
    configure_file(link/dbgfile/${f} ${DBGFILE_TEST_DIR}/${f} COPYONLY)
endforeach()
add_test(NAME ld69_dbgfile
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/link/dbgfile/dbgfile.dbg
            ${CMAKE_COMMAND} -E rm -f main.o ext.o putc.o dbgfile.lib dbgfile.dbg
            THEN $<TARGET_FILE:ca69> -g main.s
            THEN $<TARGET_FILE:ca69> -g ext.s
            THEN $<TARGET_FILE:ca69> putc.s
            THEN $<TARGET_FILE:ar69> r dbgfile.lib ext.o
            THEN $<TARGET_FILE:ld69> --config dbgfile.cfg -o dbgfile.srec --dbgfile dbgfile.dbg
                 main.o putc.o dbgfile.lib
            THEN ${CMAKE_COMMAND} -E cat dbgfile.dbg
    WORKING_DIRECTORY ${DBGFILE_TEST_DIR})
add_test(NAME ld69_dbgfile_needs_value COMMAND ld69 --config x.cfg x.o --dbgfile)
set_tests_properties(ld69_dbgfile_needs_value PROPERTIES
    PASS_REGULAR_EXPRESSION "--dbgfile needs a file name")
# Every export is computed, so one that nothing uses fails the link if its
# value has an error, with a map file or without one.
ld69_link_test(ld69_unused_export_setup
    $<TARGET_FILE:ca69> unused-export.s
    THEN $<TARGET_FILE:ca69> unused-zero.s)
set_tests_properties(ld69_unused_export_setup PROPERTIES FIXTURES_SETUP unused_export)
add_test(NAME ld69_unused_export_error
    COMMAND ld69 --config unused-export.cfg -o unused.bin unused-export.o unused-zero.o
    WORKING_DIRECTORY ${LINK_TEST_DIR})
set_tests_properties(ld69_unused_export_error PROPERTIES
    FIXTURES_REQUIRED unused_export
    PASS_REGULAR_EXPRESSION "^unused-export.s:5:1: error: division by zero\r?\n$")
# Libraries (tests/link/lib/README.md): the fixture assembles the modules
# and makes the libraries; each test links its own output file.
set(LIB_TEST_DIR ${LINK_TEST_DIR}/lib)
foreach(f main.s puts.s putc.s getc.s crlf.s late.s lib.cfg)
    configure_file(link/lib/${f} ${LIB_TEST_DIR}/${f} COPYONLY)
endforeach()
file(MAKE_DIRECTORY ${LIB_TEST_DIR}/libdir ${LIB_TEST_DIR}/objdir)
add_test(NAME ld69_lib_setup
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
            ${CMAKE_COMMAND} -E rm -f a.lib b.lib extra.lib libdir/alib
            THEN $<TARGET_FILE:ca69> main.s
            THEN $<TARGET_FILE:ca69> puts.s
            THEN $<TARGET_FILE:ca69> putc.s
            THEN $<TARGET_FILE:ca69> getc.s
            THEN $<TARGET_FILE:ca69> crlf.s
            THEN $<TARGET_FILE:ca69> late.s
            THEN $<TARGET_FILE:ar69> r a.lib getc.o putc.o crlf.o puts.o
            THEN $<TARGET_FILE:ar69> r b.lib puts.o putc.o getc.o
            THEN $<TARGET_FILE:ar69> r extra.lib getc.o
            THEN ${CMAKE_COMMAND} -E copy a.lib libdir/alib
            THEN ${CMAKE_COMMAND} -E copy main.o objdir/main.o
    WORKING_DIRECTORY ${LIB_TEST_DIR})
set_tests_properties(ld69_lib_setup PROPERTIES FIXTURES_SETUP ld69_lib)
# ld69_lib_test(<name> <expected-image> <ld69 args...>): link to
# <name>.bin and compare it with tests/link/lib/<expected-image>.
function(ld69_lib_test name expected)
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
                ${CMAKE_COMMAND} -E rm -f ${name}.bin
                THEN $<TARGET_FILE:ld69> --config lib.cfg -o ${name}.bin ${ARGN}
                THEN ${CMAKE_COMMAND} -E compare_files ${name}.bin
                     ${CMAKE_CURRENT_SOURCE_DIR}/link/lib/${expected}
        WORKING_DIRECTORY ${LIB_TEST_DIR})
    set_tests_properties(${name} PROPERTIES FIXTURES_REQUIRED ld69_lib)
endfunction()
# Members pulled in by the program and by other members, in library
# order; a library that adds nothing.
ld69_lib_test(ld69_lib_order order-a.bin main.o a.lib extra.lib)
ld69_lib_test(ld69_lib_order_other order-b.bin main.o b.lib)
# -u pulls in a member nothing imports.
ld69_lib_test(ld69_lib_force_import forced.bin -u crlf main.o a.lib)
ld69_lib_test(ld69_lib_force_import_long forced.bin --force-import crlf:absolute main.o a.lib)
# Search paths: -L, --obj-path, --lib for a name without .lib, and the
# environment's directories.
# (cmake takes -L as its own option, as it does -C, so -L is tested by
# running ld69 directly, and the image compared by a second test.)
add_test(NAME ld69_lib_paths
    COMMAND ld69 --config lib.cfg -o paths.bin -L libdir --obj-path objdir main.o --lib alib
    WORKING_DIRECTORY ${LIB_TEST_DIR})
set_tests_properties(ld69_lib_paths PROPERTIES FIXTURES_REQUIRED ld69_lib
    FIXTURES_SETUP ld69_lib_paths)
add_test(NAME ld69_lib_paths_image
    COMMAND ${CMAKE_COMMAND} -E compare_files paths.bin
            ${CMAKE_CURRENT_SOURCE_DIR}/link/lib/order-a.bin
    WORKING_DIRECTORY ${LIB_TEST_DIR})
set_tests_properties(ld69_lib_paths_image PROPERTIES FIXTURES_REQUIRED ld69_lib_paths)
ld69_lib_test(ld69_lib_long_paths order-a.bin --lib-path libdir --obj main.o --lib alib)
add_test(NAME ld69_lib_env_paths
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
            ${CMAKE_COMMAND} -E rm -f env.bin
            THEN ${CMAKE_COMMAND} -E env LD69_LIB=libdir LD69_OBJ=objdir
                 $<TARGET_FILE:ld69> --config lib.cfg -o env.bin main.o --lib alib
            THEN ${CMAKE_COMMAND} -E compare_files env.bin
                 ${CMAKE_CURRENT_SOURCE_DIR}/link/lib/order-a.bin
    WORKING_DIRECTORY ${LIB_TEST_DIR})
set_tests_properties(ld69_lib_env_paths PROPERTIES FIXTURES_REQUIRED ld69_lib)
# The map names members lib(member).
add_test(NAME ld69_lib_map
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/link/lib/lib.map
            ${CMAKE_COMMAND} -E rm -f map.bin lib.map
            THEN $<TARGET_FILE:ld69> --config lib.cfg -o map.bin -m lib.map main.o a.lib extra.lib
            THEN ${CMAKE_COMMAND} -E cat lib.map
    WORKING_DIRECTORY ${LIB_TEST_DIR})
set_tests_properties(ld69_lib_map PROPERTIES FIXTURES_REQUIRED ld69_lib)
# ld69_lib_message_test(<name> <regex> <ld69 args...>)
function(ld69_lib_message_test name regex)
    add_test(NAME ${name} COMMAND ld69 --config lib.cfg -o ${name}.bin ${ARGN}
        WORKING_DIRECTORY ${LIB_TEST_DIR})
    set_tests_properties(${name} PROPERTIES FIXTURES_REQUIRED ld69_lib
        PASS_REGULAR_EXPRESSION "${regex}")
endfunction()
# A library isn't searched for what comes after it.
ld69_lib_message_test(ld69_lib_before_object
    "main.s:3:17: error: 'puts' is imported, but nothing exports it" a.lib main.o)
ld69_lib_message_test(ld69_lib_later_object
    "late.s:2:17: error: 'getc' is imported, but nothing exports it" main.o a.lib late.o)
ld69_lib_message_test(ld69_lib_force_unresolved
    "ld69: error: 'nothere' is imported with -u, but nothing exports it" -u nothere main.o a.lib)
ld69_lib_message_test(ld69_lib_force_direct
    "ld69: warning: 'putc' is imported with -u as direct, but a.lib\\(putc.o\\) defines it as absolute"
    -u putc:direct main.o a.lib)
ld69_lib_message_test(ld69_lib_force_size
    "ld69: error: address size 'zp' is unknown \\(use absolute or direct\\)" -u puts:zp main.o)
# -D and -S on the command line (milestone 9, task 1); their effects are
# compared with ld65's in tests/ca65 (cfgsyms, deflib, startaddr).
ld69_lib_message_test(ld69_define_duplicate
    "puts.s:6:1: error: 'puts' is already defined by the command line \\(-D\\)"
    --define puts=1 main.o puts.o putc.o)
ld69_lib_message_test(ld69_define_invalid
    "ld69: error: invalid symbol definition '9x=1' \\(use -D SYM or SYM=VALUE\\)" --define 9x=1 main.o)
ld69_lib_message_test(ld69_define_invalid_short
    "ld69: error: invalid symbol definition '9x' \\(use -D SYM or SYM=VALUE\\)" -D9x main.o)
ld69_lib_message_test(ld69_define_invalid_value
    "ld69: error: invalid symbol definition 'puts=zz' \\(use -D SYM or SYM=VALUE\\)" -Dputs=zz main.o)
# -D's forms (issue #85): -DSYM=VALUE in one word, as ld65's, and a name
# alone, -DSYM or -D SYM, as the value 0, as ca69's. main.o's 'puts' is
# defined, not linked: define.bin calls $1234, define0.bin $0000. (cmake
# takes -D as its own option, so ld69 runs directly, and a second test
# compares the image.)
function(ld69_define_test name expected)
    add_test(NAME ${name}
        COMMAND ld69 --config lib.cfg -o ${name}.bin ${ARGN} main.o
        WORKING_DIRECTORY ${LIB_TEST_DIR})
    set_tests_properties(${name} PROPERTIES FIXTURES_REQUIRED ld69_lib
        FIXTURES_SETUP ${name})
    add_test(NAME ${name}_image
        COMMAND ${CMAKE_COMMAND} -E compare_files ${name}.bin
                ${CMAKE_CURRENT_SOURCE_DIR}/link/lib/${expected}
        WORKING_DIRECTORY ${LIB_TEST_DIR})
    set_tests_properties(${name}_image PROPERTIES FIXTURES_REQUIRED ${name})
endfunction()
ld69_define_test(ld69_define_one_word define.bin -Dputs=$1234)
ld69_define_test(ld69_define_next_word define.bin -D puts=0x1234)
ld69_define_test(ld69_define_long define.bin --define puts=4660)
ld69_define_test(ld69_define_name_one_word define0.bin -Dputs)
ld69_define_test(ld69_define_name_next_word define0.bin -D puts)
ld69_lib_message_test(ld69_start_invalid
    "ld69: error: invalid start address '\\$10000' \\(use \\$0000 to \\$FFFF\\)"
    --start-addr $10000 main.o)
ld69_lib_message_test(ld69_start_twice
    "ld69: error: the start address is given twice" -S 1 --start-addr 2 main.o)
ld69_lib_message_test(ld69_lib_not_found
    "ld69: error: input file 'none.lib' not found" main.o none.lib)

# The SB 6809 Mk2 ROM, ported from lwasm syntax (tests/link/mk2/README.md):
# five modules linked into a 32K EEPROM image, identical to lwlink's.
set(MK2_TEST_DIR ${LINK_TEST_DIR}/mk2)
foreach(f monitor.s acia.s stdio.s registers.s vectors.s acia.h.s ansi.h.s ascii.h.s cc.h.s
        registers.h.s stdio.h.s msbasic.bin mk2.cfg mk2-srec.cfg mk2-ihex.cfg hello.s hello.cfg)
    configure_file(link/mk2/${f} ${MK2_TEST_DIR}/${f} COPYONLY)
endforeach()
add_test(NAME ld69_link_mk2
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
            ${CMAKE_COMMAND} -E rm -f mk2.bin
            THEN $<TARGET_FILE:ca69> monitor.s
            THEN $<TARGET_FILE:ca69> acia.s
            THEN $<TARGET_FILE:ca69> stdio.s
            THEN $<TARGET_FILE:ca69> registers.s
            THEN $<TARGET_FILE:ca69> vectors.s
            THEN $<TARGET_FILE:ld69> --config mk2.cfg -o mk2.bin
                 monitor.o acia.o stdio.o vectors.o registers.o
            THEN ${CMAKE_COMMAND} -E compare_files mk2.bin
                 ${CMAKE_CURRENT_SOURCE_DIR}/link/mk2/mk2.bin
    WORKING_DIRECTORY ${MK2_TEST_DIR})
set_tests_properties(ld69_link_mk2 PROPERTIES FIXTURES_SETUP mk2)
# ... and as S-records and Intel HEX (converted back to mk2.bin with
# srec_cat before they were committed; see the README).
foreach(fmt srec ihex)
    if(fmt STREQUAL "srec")
        set(ext srec)
    else()
        set(ext hex)
    endif()
    add_test(NAME ld69_link_mk2_${fmt}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
                ${CMAKE_COMMAND} -E rm -f mk2.${ext}
                THEN $<TARGET_FILE:ld69> --config mk2-${fmt}.cfg -o mk2.${ext}
                     monitor.o acia.o stdio.o vectors.o registers.o
                THEN ${CMAKE_COMMAND} -E compare_files mk2.${ext}
                     ${CMAKE_CURRENT_SOURCE_DIR}/link/mk2/mk2.${ext}
        WORKING_DIRECTORY ${MK2_TEST_DIR})
    set_tests_properties(ld69_link_mk2_${fmt} PROPERTIES FIXTURES_REQUIRED mk2)
endforeach()
# ... and its map, which gives the addresses of the ROM's routines.
add_test(NAME ld69_link_mk2_map
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/link/mk2/mk2.map
            ${CMAKE_COMMAND} -E rm -f mk2-map.bin mk2.map
            THEN $<TARGET_FILE:ld69> --config mk2.cfg -o mk2-map.bin -m mk2.map
                 monitor.o acia.o stdio.o vectors.o registers.o
            THEN ${CMAKE_COMMAND} -E cat mk2.map
    WORKING_DIRECTORY ${MK2_TEST_DIR})
set_tests_properties(ld69_link_mk2_map PROPERTIES FIXTURES_REQUIRED mk2)
# Milestone 8's acceptance: the modules but vectors.o in a library, from
# which ld69 links all of them (vectors.o imports from monitor.o and
# acia.o, which import from the others) in the same places, so the image
# is mk2.bin. The map is mk2.map but for the members' names and
# vectors.o's place in the list of modules.
add_test(NAME ld69_link_mk2_lib
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/link/mk2/mk2-lib.map
            ${CMAKE_COMMAND} -E rm -f mk2.lib mk2-lib.bin mk2-lib.map
            THEN $<TARGET_FILE:ar69> r mk2.lib monitor.o acia.o stdio.o registers.o
            THEN $<TARGET_FILE:ld69> --config mk2.cfg -o mk2-lib.bin -m mk2-lib.map
                 vectors.o mk2.lib
            THEN ${CMAKE_COMMAND} -E compare_files mk2-lib.bin
                 ${CMAKE_CURRENT_SOURCE_DIR}/link/mk2/mk2.bin
            THEN ${CMAKE_COMMAND} -E cat mk2-lib.map
    WORKING_DIRECTORY ${MK2_TEST_DIR})
set_tests_properties(ld69_link_mk2_lib PROPERTIES FIXTURES_REQUIRED mk2)
# Milestone 9's acceptance: the modules assembled with -g, the debug file
# names their lines at the addresses mk2.map gives (dbgfile_check: each
# export has the map's value, and each label's line made bytes there),
# and the image is mk2.bin still. cc65's own reader (src/dbginfo in cc65)
# reads it too; checked by hand.
add_executable(dbgfile_check support/dbgfile_check.c)
target_link_libraries(dbgfile_check PRIVATE ca69_warnings)
target_include_directories(dbgfile_check PRIVATE ${PROJECT_SOURCE_DIR}/src)
add_test(NAME ld69_link_mk2_dbgfile
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
            ${CMAKE_COMMAND} -E rm -f monitor-g.o acia-g.o stdio-g.o registers-g.o vectors-g.o
                 mk2-g.bin mk2-g.map mk2.dbg
            THEN $<TARGET_FILE:ca69> -g -o monitor-g.o monitor.s
            THEN $<TARGET_FILE:ca69> -g -o acia-g.o acia.s
            THEN $<TARGET_FILE:ca69> -g -o stdio-g.o stdio.s
            THEN $<TARGET_FILE:ca69> -g -o registers-g.o registers.s
            THEN $<TARGET_FILE:ca69> -g -o vectors-g.o vectors.s
            THEN $<TARGET_FILE:ld69> --config mk2.cfg -o mk2-g.bin -m mk2-g.map --dbgfile mk2.dbg
                 monitor-g.o acia-g.o stdio-g.o vectors-g.o registers-g.o
            THEN ${CMAKE_COMMAND} -E compare_files mk2-g.bin
                 ${CMAKE_CURRENT_SOURCE_DIR}/link/mk2/mk2.bin
            THEN $<TARGET_FILE:dbgfile_check> mk2.dbg
                 ${CMAKE_CURRENT_SOURCE_DIR}/link/mk2/mk2.map
    WORKING_DIRECTORY ${MK2_TEST_DIR})
# A program for the Mk2's RAM, as Intel HEX (tools/mk2emu runs it in an
# emulator of the Mk2, with the ROM as ld69_link_mk2_ihex writes it).
add_test(NAME ld69_link_mk2_hello
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
            ${CMAKE_COMMAND} -E rm -f hello.o hello.hex
            THEN $<TARGET_FILE:ca69> hello.s
            THEN $<TARGET_FILE:ld69> --config hello.cfg -o hello.hex hello.o
            THEN ${CMAKE_COMMAND} -E compare_files hello.hex
                 ${CMAKE_CURRENT_SOURCE_DIR}/link/mk2/hello.hex
    WORKING_DIRECTORY ${MK2_TEST_DIR})

# Nothing is written after an error: here, imports nothing exports.
ld69_link_test(ld69_link_unresolved
    ${CMAKE_COMMAND} -E rm -f unresolved.bin
    THEN $<TARGET_FILE:ca69> -o unresolved.o two-main.s
    THEN FAILS $<TARGET_FILE:ld69> --config two.cfg -o unresolved.bin unresolved.o
    THEN FAILS ${CMAKE_COMMAND} -E cat unresolved.bin)
# Nothing is written after an error.
ld69_link_test(ld69_no_output_after_error
    ${CMAKE_COMMAND} -E rm -f small.bin
    THEN $<TARGET_FILE:ca69> -o small.o one.s
    THEN FAILS $<TARGET_FILE:ld69> --config small.cfg -o small.bin small.o
    THEN FAILS ${CMAKE_COMMAND} -E cat small.bin)

# Tests compared with ca65 (tests/ca65/README.md): each NAME.s there,
# assembled with ca69 and linked with ld69 (NAME.cfg, or ca65.cfg), must
# give the image ca65 and ld65 give, NAME.bin (written by
# tools/ca65ref.py). The sources are read where they are, so .include and
# .incbin find the files next to them; the outputs go to the build tree.
set(CA65_TEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/ca65)
file(MAKE_DIRECTORY ${CA65_TEST_DIR})
file(GLOB CA65_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ca65/*.s)
foreach(src ${CA65_TEST_SOURCES})
    get_filename_component(name ${src} NAME_WE)
    set(cfg ${CMAKE_CURRENT_SOURCE_DIR}/ca65/${name}.cfg)
    if(NOT EXISTS ${cfg})
        set(cfg ${CMAKE_CURRENT_SOURCE_DIR}/ca65/ca65.cfg)
    endif()
    add_test(NAME ca65_${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
                ${CMAKE_COMMAND} -E rm -f ${name}.o ${name}.bin
                THEN $<TARGET_FILE:ca69> -o ${name}.o ${src}
                THEN $<TARGET_FILE:ld69> --config ${cfg} -o ${name}.bin ${name}.o
                THEN ${CMAKE_COMMAND} -E compare_files ${name}.bin
                     ${CMAKE_CURRENT_SOURCE_DIR}/ca65/${name}.bin
        WORKING_DIRECTORY ${CA65_TEST_DIR})
endforeach()
# ... and each test of several modules, a directory NAME with a file `link`
# (tests/ca65/README.md): its modules assembled, its libraries made with
# ar69, and the whole linked as the file says, to NAME.bin.
file(GLOB CA65_LINK_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ca65/*/link)
foreach(link_file ${CA65_LINK_FILES})
    get_filename_component(dir ${link_file} DIRECTORY)
    get_filename_component(name ${dir} NAME)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${link_file})
    set(cfg ${CMAKE_CURRENT_SOURCE_DIR}/ca65/${name}.cfg)
    if(NOT EXISTS ${cfg})
        set(cfg ${CMAKE_CURRENT_SOURCE_DIR}/ca65/ca65.cfg)
    endif()
    set(commands ${CMAKE_COMMAND} -E rm -f ${name}.bin)
    file(GLOB modules ${dir}/*.s)
    foreach(src ${modules})
        get_filename_component(module ${src} NAME_WE)
        list(APPEND commands THEN $<TARGET_FILE:ca69> -o ${module}.o ${src})
    endforeach()
    set(link_args "")
    file(STRINGS ${link_file} lines)
    foreach(line ${lines})
        string(REGEX REPLACE "#.*" "" line "${line}")
        separate_arguments(words UNIX_COMMAND "${line}")
        if(NOT words)
            continue()
        endif()
        list(POP_FRONT words keyword)
        if(keyword STREQUAL "library")
            list(POP_FRONT words lib)
            list(APPEND commands THEN ${CMAKE_COMMAND} -E rm -f ${lib})
            list(TRANSFORM words APPEND .o)
            list(APPEND commands THEN $<TARGET_FILE:ar69> r ${lib} ${words})
        elseif(keyword STREQUAL "link")
            set(link_args ${words})
        else()
            message(FATAL_ERROR "${link_file}: unknown line '${line}'")
        endif()
    endforeach()
    file(MAKE_DIRECTORY ${CA65_TEST_DIR}/${name})
    add_test(NAME ca65_${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
                ${commands}
                THEN $<TARGET_FILE:ld69> --config ${cfg} -o ${name}.bin ${link_args}
                THEN ${CMAKE_COMMAND} -E compare_files ${name}.bin
                     ${CMAKE_CURRENT_SOURCE_DIR}/ca65/${name}.bin
        WORKING_DIRECTORY ${CA65_TEST_DIR}/${name})
endforeach()

# tr69's command line. The sources are copied into the build tree and
# named relative to it, so the names the translation shows don't depend
# on where the tree is.
set(TR69_TEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/tr69)
foreach(f sample.asm error.asm far.asm tokens.asm parens.asm a09-first.asm a09-second.asm
          a09-errors.asm asmb-main.asm asmb-lib.txt asmb-errors.asm asmb-macros.asm
          asmb-macro-errors.asm)
    configure_file(data/tr69/${f} ${TR69_TEST_DIR}/${f} COPYONLY)
endforeach()
function(tr69_output_test name expected)
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/${expected} ${ARGN}
        WORKING_DIRECTORY ${TR69_TEST_DIR})
endfunction()
function(tr69_message_test name regex)
    add_test(NAME ${name} COMMAND tr69 ${ARGN} WORKING_DIRECTORY ${TR69_TEST_DIR})
    set_tests_properties(${name} PROPERTIES PASS_REGULAR_EXPRESSION "${regex}")
endfunction()

tr69_output_test(tr69_translation tr69/sample.s
    ${CMAKE_COMMAND} -E rm -f translation.s
    THEN $<TARGET_FILE:tr69> --dialect as9 -o translation.s sample.asm
    THEN ${CMAKE_COMMAND} -E cat translation.s)
tr69_output_test(tr69_ld_config tr69/sample.cfg
    ${CMAKE_COMMAND} -E rm -f config.s config.cfg
    THEN $<TARGET_FILE:tr69> --dialect as9 -o config.s --ld-config config.cfg sample.asm
    THEN ${CMAKE_COMMAND} -E cat config.cfg)
# Without -o, the input's name with .s.
tr69_output_test(tr69_default_output_name tr69/sample.s
    ${CMAKE_COMMAND} -E rm -f sample.s
    THEN $<TARGET_FILE:tr69> --dialect as9 sample.asm
    THEN ${CMAKE_COMMAND} -E cat sample.s)
# Nothing is written after an error.
tr69_output_test(tr69_no_output_after_error empty.out
    ${CMAKE_COMMAND} -E rm -f error.s error.cfg
    THEN FAILS $<TARGET_FILE:tr69> --dialect as9 --ld-config error.cfg error.asm
    THEN FAILS ${CMAKE_COMMAND} -E cat error.s
    THEN FAILS ${CMAKE_COMMAND} -E cat error.cfg)
tr69_message_test(tr69_error_message
    "error.asm:1:17: error: 'UNDEFINED' is not defined" --dialect as9 -o none.s error.asm)
tr69_message_test(tr69_version "^tr69 ${PROJECT_VERSION}\r?\n$" --version)
tr69_message_test(tr69_help "Usage: tr69 --dialect NAME" --help)
tr69_message_test(tr69_no_dialect "tr69: error: no dialect given" sample.asm)
tr69_message_test(tr69_unknown_dialect "tr69 has no dialect 'lwasm'" --dialect lwasm sample.asm)
tr69_message_test(tr69_no_input "no input file" --dialect as9)
tr69_message_test(tr69_input_as_output "'sample.asm' is an input file; name another output with -o"
    --dialect as9 -o sample.asm sample.asm)
# The a09 dialect: one version's translation (from --define), of two
# files read as one, the first ending at END; and its messages.
tr69_output_test(tr69_a09_translation tr69/a09.s
    ${CMAKE_COMMAND} -E rm -f a09.s
    THEN $<TARGET_FILE:tr69> --dialect a09 --define VER=2 -o a09.s a09-first.asm
         a09-second.asm
    THEN ${CMAKE_COMMAND} -E cat a09.s)
tr69_output_test(tr69_a09_assembles empty.out
    ${CMAKE_COMMAND} -E rm -f a09-asm.s a09-asm.o
    THEN $<TARGET_FILE:tr69> --dialect a09 --define VER=2 -o a09-asm.s a09-first.asm
         a09-second.asm
    THEN $<TARGET_FILE:ca69> -o a09-asm.o a09-asm.s)
tr69_message_test(tr69_a09_condition
    "a09-errors.asm:2:17: error: tr69 needs to know if's condition"
    --dialect a09 -o none.s a09-errors.asm)
tr69_message_test(tr69_a09_unsupported
    "a09-errors.asm:5:9: error: a09's MACRO isn't supported by tr69's a09 dialect"
    --dialect a09 -o none.s a09-errors.asm)
tr69_message_test(tr69_a09_local_label
    "a09-errors.asm:6:17: error: a09's local labels \\('1B'\\) aren't supported"
    --dialect a09 -o none.s a09-errors.asm)
tr69_message_test(tr69_a09_lea_not_indexed
    "a09-errors.asm:7:17: error: 'leax' needs an indexed operand"
    --dialect a09 -o none.s a09-errors.asm)
tr69_message_test(tr69_a09_symlen
    "a09-errors.asm:8:17: error: tr69 reads a name's first 32 characters, as a09 does by default: a lower SYMLEN isn't supported"
    --dialect a09 -o none.s a09-errors.asm)
tr69_message_test(tr69_a09_defined_twice_32
    "a09-errors.asm:10:1: error: 'LONGNAMELONGNAMELONGNAMELONGNAME2' is defined twice: a09 reads only a name's first 32 characters, and takes it as 'LONGNAMELONGNAMELONGNAMELONGNAME1'"
    --dialect a09 -o none.s a09-errors.asm)
tr69_message_test(tr69_a09_spelling
    "a09-errors.asm:11:17: warning: 'LONGNAMELONGNAMELONGNAMELONGNAME' is 'LONGNAMELONGNAMELONGNAMELONGNAME1' to a09, which reads only a name's first 32 characters: written as 'LONGNAMELONGNAMELONGNAMELONGNAME1'"
    --dialect a09 -o none.s a09-errors.asm)
tr69_message_test(tr69_define_not_a09
    "-D gives values for the a09 and asmb dialects: the as9 dialect has none"
    --dialect as9 --define X=1 sample.asm)
# The asmb dialect: LIB's lines, from their own file, and &A from --define.
tr69_output_test(tr69_asmb_lines tr69/asmb.lines
    $<TARGET_FILE:tr69> --dialect asmb --define A=7 --dump-lines asmb-main.asm)
# Its linker configuration: a FLEX binary, with -e for END's transfer address.
tr69_output_test(tr69_asmb_ld_config tr69/asmb.cfg
    ${CMAKE_COMMAND} -E rm -f asmb-main.s asmb.cfg
    THEN $<TARGET_FILE:tr69> --dialect asmb --define A=7 -o asmb-main.s
         --ld-config asmb.cfg asmb-main.asm
    THEN ${CMAKE_COMMAND} -E cat asmb.cfg)
tr69_message_test(tr69_asmb_parameter
    "invalid parameter 'X=1' \\(use A=TEXT, B=TEXT or C=TEXT, for &A, &B or &C\\)"
    --dialect asmb --define X=1 asmb-main.asm)
tr69_message_test(tr69_asmb_long_name
    "asmb-errors.asm:2:17: warning: 'LONGLA' is 'LONGLABEL' to ASMB, which reads only a name's first 6 characters: written as 'LONGLABEL'"
    --dialect asmb -o none.s asmb-errors.asm)
tr69_message_test(tr69_asmb_long_name_twice
    "asmb-errors.asm:13:1: error: 'LONGLAB2' is defined twice: ASMB reads only a name's first 6 characters, and takes it as 'LONGLABEL'"
    --dialect asmb -o none.s asmb-errors.asm)
tr69_message_test(tr69_asmb_no_lib
    "asmb-errors.asm:3: error: LIB's file 'NOFILE' isn't there \\(as NOFILE.TXT, in lower or upper case\\)"
    --dialect asmb -o none.s asmb-errors.asm)
tr69_message_test(tr69_asmb_emitted_if
    "asmb-errors.asm:5:1: error: tr69 needs to know the condition of the IF around 'INSIDE'"
    --dialect asmb -o none.s asmb-errors.asm)
tr69_message_test(tr69_asmb_if_skip
    "asmb-errors.asm:7:18: error: a count of lines to skip is ASMB's only in a macro"
    --dialect asmb -o none.s asmb-errors.asm)
tr69_message_test(tr69_asmb_unsupported
    "asmb-errors.asm:8:9: error: ASMB's GLOBAL isn't supported by tr69's asmb dialect"
    --dialect asmb -o none.s asmb-errors.asm)
tr69_message_test(tr69_asmb_condition
    "asmb-errors.asm:9:17: error: tr69 needs to know IF's condition"
    --dialect asmb -o none.s asmb-errors.asm)
tr69_message_test(tr69_asmb_label
    "asmb-errors.asm:12:1: error: ASMB can't read the label 'BAD:'"
    --dialect asmb -o none.s asmb-errors.asm)
# Macros: the definition and the call as comments, then the expansion's
# lines, all at the call's line; a call inside a macro, an IF-skip loop.
tr69_output_test(tr69_asmb_macro_lines tr69/asmb-macros.lines
    $<TARGET_FILE:tr69> --dialect asmb --dump-lines asmb-macros.asm)
tr69_message_test(tr69_asmb_macro_no_name
    "asmb-macro-errors.asm:1:1: error: MACRO needs the macro's name in its label field"
    --dialect asmb -o none.s asmb-macro-errors.asm)
tr69_message_test(tr69_asmb_macro_twice
    "asmb-macro-errors.asm:7:1: error: the macro 'TWO' is defined twice"
    --dialect asmb -o none.s asmb-macro-errors.asm)
tr69_message_test(tr69_asmb_macro_no_parameter
    "asmb-macro-errors.asm:5:20: warning: the call gives no parameter 2, which tr69 makes nothing: ASMB puts in what an earlier call left\nasmb-macro-errors.asm:9: note: in a call of macro 'TWO'"
    --dialect asmb -o none.s asmb-macro-errors.asm)
tr69_message_test(tr69_asmb_exitm
    "asmb-macro-errors.asm:10:9: error: EXITM is ASMB's only in a macro"
    --dialect asmb -o none.s asmb-macro-errors.asm)
tr69_message_test(tr69_asmb_dup
    "asmb-macro-errors.asm:11:9: error: DUP is ASMB's only in a macro"
    --dialect asmb -o none.s asmb-macro-errors.asm)
tr69_message_test(tr69_asmb_endd
    "asmb-macro-errors.asm:12:9: error: ENDD without DUP"
    --dialect asmb -o none.s asmb-macro-errors.asm)
tr69_message_test(tr69_asmb_endm
    "asmb-macro-errors.asm:13:9: error: ENDM without MACRO"
    --dialect asmb -o none.s asmb-macro-errors.asm)
tr69_message_test(tr69_asmb_macro_long_name
    "asmb-macro-errors.asm:17:9: warning: 'LONGMAC2' is the macro 'LONGMAC1' to ASMB, which reads only a name's first 6 characters"
    --dialect asmb -o none.s asmb-macro-errors.asm)
tr69_message_test(tr69_asmb_skip_unknown
    "asmb-macro-errors.asm:19:17: error: tr69 needs to know the condition of an IF that skips lines\nasmb-macro-errors.asm:22: note: in a call of macro 'SKIP'"
    --dialect asmb -o none.s asmb-macro-errors.asm)
tr69_message_test(tr69_asmb_dup_count
    "asmb-macro-errors.asm:24:17: error: DUP's count, 300, is outside 1-255"
    --dialect asmb -o none.s asmb-macro-errors.asm)
tr69_message_test(tr69_asmb_no_endm
    "asmb-macro-errors.asm:29: error: MACRO without ENDM"
    --dialect asmb -o none.s asmb-macro-errors.asm)
tr69_message_test(tr69_a09_no_features
    "the a09 dialect has no feature 'parentheses' \\(it has none\\)"
    --dialect a09 --dialect-feature parentheses a09-first.asm)

# Each line of the translation after the line it came from.
tr69_output_test(tr69_dump_lines tr69/sample.lines
    $<TARGET_FILE:tr69> --dialect as9 --dump-lines sample.asm)
# The parentheses feature, in both programs.
tr69_output_test(tr69_parentheses tr69/parens.s
    ${CMAKE_COMMAND} -E rm -f parens.s
    THEN $<TARGET_FILE:tr69> --dialect as9 --dialect-feature parentheses -o parens.s parens.asm
    THEN ${CMAKE_COMMAND} -E cat parens.s)
tr69_output_test(ca69_dialect_parentheses tr69/parens.code
    $<TARGET_FILE:ca69> --dialect as9 --dialect-feature parentheses --dump-code parens.asm)
tr69_message_test(tr69_unknown_feature "the as9 dialect has no feature 'brackets'"
    --dialect as9 --dialect-feature brackets sample.asm)

# ca69 --dialect: the translation assembled as it is made.
tr69_output_test(ca69_dialect_ld_config tr69/sample.cfg
    ${CMAKE_COMMAND} -E rm -f dialect.o dialect.cfg
    THEN $<TARGET_FILE:ca69> --dialect as9 --ld-config dialect.cfg -o dialect.o sample.asm
    THEN ${CMAKE_COMMAND} -E cat dialect.cfg)
# Positions are the original's: tokens' lines, and ca69's messages.
tr69_output_test(ca69_dialect_tokens tr69/tokens.out
    $<TARGET_FILE:ca69> --dialect as9 --dump-tokens tokens.asm)
add_test(NAME ca69_dialect_error_position
    COMMAND ca69 --dialect as9 -o far.o far.asm WORKING_DIRECTORY ${TR69_TEST_DIR})
set_tests_properties(ca69_dialect_error_position PROPERTIES PASS_REGULAR_EXPRESSION
    "far.asm:5:16: error: target is -203 bytes away")
# The translation's errors stop it; nothing is written.
tr69_output_test(ca69_dialect_no_output_after_error empty.out
    ${CMAKE_COMMAND} -E rm -f error.o error.cfg
    THEN FAILS $<TARGET_FILE:ca69> --dialect as9 --ld-config error.cfg -o error.o error.asm
    THEN FAILS ${CMAKE_COMMAND} -E cat error.o
    THEN FAILS ${CMAKE_COMMAND} -E cat error.cfg)
add_test(NAME ca69_dialect_translation_error
    COMMAND ca69 --dialect as9 -o error.o error.asm WORKING_DIRECTORY ${TR69_TEST_DIR})
set_tests_properties(ca69_dialect_translation_error PROPERTIES PASS_REGULAR_EXPRESSION
    "error.asm:1:17: error: 'UNDEFINED' is not defined")
add_test(NAME ca69_unknown_dialect COMMAND ca69 --dialect lwasm sample.asm
    WORKING_DIRECTORY ${TR69_TEST_DIR})
set_tests_properties(ca69_unknown_dialect PROPERTIES PASS_REGULAR_EXPRESSION
    "ca69: error: ca69 has no dialect 'lwasm'")
add_test(NAME ca69_ld_config_needs_dialect COMMAND ca69 --ld-config x.cfg sample.asm
    WORKING_DIRECTORY ${TR69_TEST_DIR})
set_tests_properties(ca69_ld_config_needs_dialect PROPERTIES PASS_REGULAR_EXPRESSION
    "--ld-config writes the configuration of a translation or of -A's blocks: it needs --dialect or -A")
add_test(NAME ca69_dialect_feature_needs_dialect
    COMMAND ca69 --dialect-feature parentheses sample.asm WORKING_DIRECTORY ${TR69_TEST_DIR})
set_tests_properties(ca69_dialect_feature_needs_dialect PROPERTIES PASS_REGULAR_EXPRESSION
    "--dialect-feature changes how a translation reads its source: it needs --dialect")
add_test(NAME ca69_unknown_dialect_feature
    COMMAND ca69 --dialect as9 --dialect-feature brackets sample.asm
    WORKING_DIRECTORY ${TR69_TEST_DIR})
set_tests_properties(ca69_unknown_dialect_feature PROPERTIES PASS_REGULAR_EXPRESSION
    "the as9 dialect has no feature 'brackets'")

# Tests compared with as9 (tests/as9/README.md): each NAME.asm there,
# translated by tr69 (which writes the linker configuration too),
# assembled with ca69 and linked with ld69 to S-records, must hold the
# bytes as9 made, NAME.s19 (written by tools/as9ref.py), at the same
# addresses. image_compare compares them as memory.
add_executable(image_compare support/image_compare.c)
target_link_libraries(image_compare PRIVATE ca69_warnings)
set(AS9_TEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/as9)
file(MAKE_DIRECTORY ${AS9_TEST_DIR})
file(GLOB AS9_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/as9/*.asm)
foreach(src ${AS9_TEST_SOURCES})
    get_filename_component(name ${src} NAME_WE)
    add_test(NAME as9_${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
                ${CMAKE_COMMAND} -E rm -f ${name}.s ${name}.cfg ${name}.o ${name}.s19
                THEN $<TARGET_FILE:tr69> --dialect as9 -o ${name}.s --ld-config ${name}.cfg ${src}
                THEN $<TARGET_FILE:ca69> -o ${name}.o ${name}.s
                THEN $<TARGET_FILE:ld69> --config ${name}.cfg -o ${name}.s19 ${name}.o
                THEN $<TARGET_FILE:image_compare> ${name}.s19
                     ${CMAKE_CURRENT_SOURCE_DIR}/as9/${name}.s19
        WORKING_DIRECTORY ${AS9_TEST_DIR})
    # The same, translated as ca69 reads it (--dialect).
    add_test(NAME as9_dialect_${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
                ${CMAKE_COMMAND} -E rm -f ${name}-d.cfg ${name}-d.o ${name}-d.s19
                THEN $<TARGET_FILE:ca69> --dialect as9 --ld-config ${name}-d.cfg
                     -o ${name}-d.o ${src}
                THEN $<TARGET_FILE:ld69> --config ${name}-d.cfg -o ${name}-d.s19 ${name}-d.o
                THEN $<TARGET_FILE:image_compare> ${name}-d.s19
                     ${CMAKE_CURRENT_SOURCE_DIR}/as9/${name}.s19
        WORKING_DIRECTORY ${AS9_TEST_DIR})
endforeach()

# Tests compared with a09 (tests/a09/README.md), as those compared with
# as9: each NAME.asm, translated by tr69 (and by ca69 --dialect) with the
# values of its "; -D NAME=VALUE" lines, assembled and linked, must hold
# the bytes a09 made, NAME.s19 (written by tools/a09ref.py).
set(A09_TEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/a09)
file(MAKE_DIRECTORY ${A09_TEST_DIR})
file(GLOB A09_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/a09/*.asm)
foreach(src ${A09_TEST_SOURCES})
    get_filename_component(name ${src} NAME_WE)
    file(STRINGS ${src} define_lines REGEX "^; -D [A-Za-z][A-Za-z0-9_.]*=[^ ]+")
    set(defines "")
    set(ca69_defines "")
    foreach(line ${define_lines})
        string(REGEX REPLACE "^; -D ([^ ]+).*" "\\1" def "${line}")
        list(APPEND defines --define ${def})
        list(APPEND ca69_defines -D ${def})
    endforeach()
    add_test(NAME a09_${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
                ${CMAKE_COMMAND} -E rm -f ${name}.s ${name}.cfg ${name}.o ${name}.s19
                THEN $<TARGET_FILE:tr69> --dialect a09 ${defines} -o ${name}.s
                     --ld-config ${name}.cfg ${src}
                THEN $<TARGET_FILE:ca69> -o ${name}.o ${name}.s
                THEN $<TARGET_FILE:ld69> --config ${name}.cfg -o ${name}.s19 ${name}.o
                THEN $<TARGET_FILE:image_compare> ${name}.s19
                     ${CMAKE_CURRENT_SOURCE_DIR}/a09/${name}.s19
        WORKING_DIRECTORY ${A09_TEST_DIR})
    # The same, translated as ca69 reads it, with its -D: run directly,
    # since cmake -P would take -D as its own, then linked and compared.
    add_test(NAME a09_dialect_${name}_assemble
        COMMAND ca69 --dialect a09 ${ca69_defines} --ld-config ${name}-d.cfg
                -o ${name}-d.o ${src}
        WORKING_DIRECTORY ${A09_TEST_DIR})
    set_tests_properties(a09_dialect_${name}_assemble PROPERTIES
        FIXTURES_SETUP a09_dialect_${name})
    add_test(NAME a09_dialect_${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
                ${CMAKE_COMMAND} -E rm -f ${name}-d.s19
                THEN $<TARGET_FILE:ld69> --config ${name}-d.cfg -o ${name}-d.s19 ${name}-d.o
                THEN $<TARGET_FILE:image_compare> ${name}-d.s19
                     ${CMAKE_CURRENT_SOURCE_DIR}/a09/${name}.s19
        WORKING_DIRECTORY ${A09_TEST_DIR})
    set_tests_properties(a09_dialect_${name} PROPERTIES FIXTURES_REQUIRED a09_dialect_${name})
endforeach()

# Tests compared with ASMB (tests/asmb/README.md): each NAME.asm,
# translated by tr69 with the parameters of its "* -D NAME=TEXT" lines,
# assembled and linked to a FLEX binary (with -e for END's transfer
# address, if it gives one), must hold the memory and transfer address of
# the binary ASMB made, NAME.cmd (written by tools/asmbref.py).
set(ASMB_TEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/asmb)
file(MAKE_DIRECTORY ${ASMB_TEST_DIR})
file(GLOB ASMB_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/asmb/*.asm)
foreach(src ${ASMB_TEST_SOURCES})
    get_filename_component(name ${src} NAME_WE)
    file(STRINGS ${src} define_lines REGEX "^\\* -D [ABC]=")
    set(defines "")
    set(ca69_defines "")
    foreach(line ${define_lines})
        string(REGEX REPLACE "^\\* -D ([^ ]+).*" "\\1" def "${line}")
        list(APPEND defines --define ${def})
        list(APPEND ca69_defines -D ${def})
    endforeach()
    file(STRINGS ${src} transfer REGEX "^[ \t]+[Ee][Nn][Dd][ \t]+[^ \t]")
    set(entry "")
    if(transfer)
        set(entry -e __TRANSFER)
    endif()
    add_test(NAME asmb_${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
                ${CMAKE_COMMAND} -E rm -f ${name}.s ${name}.cfg ${name}.o ${name}.cmd
                THEN $<TARGET_FILE:tr69> --dialect asmb ${defines} -o ${name}.s
                     --ld-config ${name}.cfg ${src}
                THEN $<TARGET_FILE:ca69> -o ${name}.o ${name}.s
                THEN $<TARGET_FILE:ld69> --config ${name}.cfg ${entry} -o ${name}.cmd
                     ${name}.o
                THEN $<TARGET_FILE:image_compare> ${name}.cmd
                     ${CMAKE_CURRENT_SOURCE_DIR}/asmb/${name}.cmd
        WORKING_DIRECTORY ${ASMB_TEST_DIR})
    # The same, translated as ca69 reads it, with its -D: run directly,
    # since cmake -P would take -D as its own, then linked and compared.
    add_test(NAME asmb_dialect_${name}_assemble
        COMMAND ca69 --dialect asmb ${ca69_defines} --ld-config ${name}-d.cfg
                -o ${name}-d.o ${src}
        WORKING_DIRECTORY ${ASMB_TEST_DIR})
    set_tests_properties(asmb_dialect_${name}_assemble PROPERTIES
        FIXTURES_SETUP asmb_dialect_${name})
    add_test(NAME asmb_dialect_${name}
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake
                ${CMAKE_CURRENT_SOURCE_DIR}/data/empty.out
                ${CMAKE_COMMAND} -E rm -f ${name}-d.cmd
                THEN $<TARGET_FILE:ld69> --config ${name}-d.cfg ${entry} -o ${name}-d.cmd
                     ${name}-d.o
                THEN $<TARGET_FILE:image_compare> ${name}-d.cmd
                     ${CMAKE_CURRENT_SOURCE_DIR}/asmb/${name}.cmd
        WORKING_DIRECTORY ${ASMB_TEST_DIR})
    set_tests_properties(asmb_dialect_${name} PROPERTIES FIXTURES_REQUIRED asmb_dialect_${name})
endforeach()
# ca69 --dialect asmb's -D gives &A-&C, and nothing else.
add_test(NAME ca69_asmb_parameter
    COMMAND ca69 --dialect asmb -D X=1 -o none.o ${CMAKE_CURRENT_SOURCE_DIR}/asmb/params.asm
    WORKING_DIRECTORY ${ASMB_TEST_DIR})
set_tests_properties(ca69_asmb_parameter PROPERTIES PASS_REGULAR_EXPRESSION
    "ca69: error: invalid parameter 'X=1' \\(use A=TEXT, B=TEXT or C=TEXT, for &A, &B or &C\\)")

add_test(NAME od69_version COMMAND od69 --version)
set_tests_properties(od69_version PROPERTIES
    PASS_REGULAR_EXPRESSION "^od69 ${PROJECT_VERSION}\r?\n$")
add_test(NAME od69_no_input COMMAND od69)
set_tests_properties(od69_no_input PROPERTIES WILL_FAIL TRUE)
add_test(NAME od69_not_an_object COMMAND od69 ${CMAKE_CURRENT_SOURCE_DIR}/data/object.s)
set_tests_properties(od69_not_an_object PROPERTIES
    PASS_REGULAR_EXPRESSION "object.s: not a valid object file: it doesn't start with the ca69 object file header")
