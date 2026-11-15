add_library(ca69_testsupport STATIC
    support/test.c
    support/golden.c)
target_include_directories(ca69_testsupport PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/support)
target_link_libraries(ca69_testsupport PUBLIC ca69common PRIVATE ca69_warnings)

# ca69_unit_test(<name> [args...]): build unit/<name>.c and register it.
function(ca69_unit_test name)
    add_executable(${name} unit/${name}.c)
    target_link_libraries(${name} PRIVATE ca69_testsupport ca69_warnings)
    add_test(NAME ${name} COMMAND ${name} ${ARGN})
endfunction()

ca69_unit_test(test_mem)
ca69_unit_test(test_strbuf)
ca69_unit_test(test_strpool)
ca69_unit_test(test_diag)

# Every golden file must parse cleanly and have an expectation on every line.
file(GLOB CA69_GOLDEN_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/golden/*.gold)
ca69_unit_test(test_golden ${CA69_GOLDEN_FILES})

# Smoke tests for the executables. Windows writes "\r\n" line endings.
add_test(NAME ca69_version COMMAND ca69 --version)
set_tests_properties(ca69_version PROPERTIES
    PASS_REGULAR_EXPRESSION "^ca69 ${PROJECT_VERSION}\r?\n$")
add_test(NAME ld69_version COMMAND ld69 --version)
set_tests_properties(ld69_version PROPERTIES
    PASS_REGULAR_EXPRESSION "^ld69 ${PROJECT_VERSION}\r?\n$")
add_test(NAME ca69_no_input COMMAND ca69)
set_tests_properties(ca69_no_input PROPERTIES WILL_FAIL TRUE)
