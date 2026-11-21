add_library(ca69common STATIC
    diag.c
    expr.c
    fileio.c
    libfile.c
    mem.c
    objfile.c
    objprint.c
    opcodes.c
    srcpos.c
    strbuf.c
    strpool.c)

target_include_directories(ca69common PUBLIC
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_BINARY_DIR}/generated)

target_link_libraries(ca69common PRIVATE ca69_warnings)
