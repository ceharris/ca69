# Everything except main() lives in a library so unit tests can link it.
add_library(ld69lib STATIC
    config.c
    link.c
    map.c
    dbgfile.c)
target_link_libraries(ld69lib PUBLIC ca69common PRIVATE ca69_warnings)

add_executable(ld69 main.c)
target_link_libraries(ld69 PRIVATE ld69lib ca69_warnings)
