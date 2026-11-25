# Check a listing of one of the manual's examples against the one its
# chapter shows, which leaves out the listing's first line (ca69 and its
# version).
#
#   cmake -DCA69=path/to/ca69 -DSOURCE=x.s -DEXPECTED=x.lst -DOUT=prefix
#         [-DOPTIONS=--list-expansions] -P manual_listing.cmake
#
# Run it in the source's directory, so that the listing names it as the
# chapter does. The object file and listing are written to OUT.o and
# OUT.lst.

execute_process(
    COMMAND "${CA69}" ${OPTIONS} -o "${OUT}.o" -l "${OUT}.lst" "${SOURCE}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "ca69 failed (${result}):\n${output}")
endif()
file(READ "${OUT}.lst" got)
file(READ "${EXPECTED}" want)
string(REPLACE "\r\n" "\n" got "${got}")
string(REPLACE "\r\n" "\n" want "${want}")
# The first line; REGEX REPLACE would take every line, since its "^"
# matches again after each replacement.
string(FIND "${got}" "\n" eol)
math(EXPR eol "${eol} + 1")
string(SUBSTRING "${got}" ${eol} -1 got)
if(NOT got STREQUAL want)
    message(FATAL_ERROR "the listing of ${SOURCE} differs from ${EXPECTED}:\n${got}")
endif()
