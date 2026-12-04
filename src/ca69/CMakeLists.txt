# Everything except main() lives in a library so unit tests can link it.
add_library(ca69asm STATIC
    asm.c
    blocks.c
    cond.c
    dbginfo.c
    define.c
    directive.c
    exprparse.c
    input.c
    listing.c
    insn.c
    macro.c
    objout.c
    scanner.c
    structs.c
    symtab.c
    tokfunc.c
    tokreader.c)
target_link_libraries(ca69asm PUBLIC ca69common PRIVATE ca69_warnings)

# The ca69 command as a function, ca69_main(), which cl69 calls too.
add_library(ca69driver STATIC driver.c)
target_link_libraries(ca69driver PUBLIC ca69asm tr69lib PRIVATE ca69_warnings)

add_executable(ca69 main.c)
target_link_libraries(ca69 PRIVATE ca69driver ca69_warnings)
