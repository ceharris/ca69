# Everything except main() lives in a library, which ca69 links too.
add_library(tr69lib STATIC
    a09.c
    as9.c
    asmb.c
    tr69.c)
target_link_libraries(tr69lib PUBLIC ca69common PRIVATE ca69_warnings)

add_executable(tr69 main.c)
target_link_libraries(tr69 PRIVATE tr69lib ca69_warnings)
