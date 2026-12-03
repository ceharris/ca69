# Everything except main() lives in a library so unit tests can link it.
add_library(ld69lib STATIC
    config.c
    link.c
    map.c
    dbgfile.c)
target_link_libraries(ld69lib PUBLIC ca69common PRIVATE ca69_warnings)

# The ld69 command as a function, ld69_main(), which cl69 calls too.
add_library(ld69driver STATIC driver.c)
target_link_libraries(ld69driver PUBLIC ld69lib PRIVATE ca69_warnings)

add_executable(ld69 main.c)
target_link_libraries(ld69 PRIVATE ld69driver ca69_warnings)
