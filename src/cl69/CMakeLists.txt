# cl69 runs ca69 and ld69 in its own process, through their drivers.
add_executable(cl69 main.c)
target_link_libraries(cl69 PRIVATE ca69driver ld69driver ca69_warnings)
