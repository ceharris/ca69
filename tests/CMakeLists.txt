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
ca69_unit_test(test_opcodes)
ca69_unit_test(test_objfile)
ca69_unit_test(test_scanner LIBS ca69asm)
ca69_unit_test(test_expr LIBS ca69asm)
ca69_unit_test(test_symtab LIBS ca69asm)
ca69_unit_test(test_asm LIBS ca69asm)
ca69_unit_test(test_objout LIBS ca69asm)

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
add_test(NAME ca69_assembly_error COMMAND ca69 ${CMAKE_CURRENT_SOURCE_DIR}/data/error.s)
set_tests_properties(ca69_assembly_error PROPERTIES
    PASS_REGULAR_EXPRESSION "error.s:2:14: error: value 256 doesn't fit in 8 bits")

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
