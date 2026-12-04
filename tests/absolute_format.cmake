# Copy the linker configuration that ca69 -A writes, with another output
# format and fill value, as cl69 -A makes it:
#
#   cmake -DIN=<cfg> -DOUT=<cfg> -DFORMAT=<bin|srec|ihex> [-DFILL=<$XX>]
#         -P absolute_format.cmake

file(READ "${IN}" text)
string(REPLACE "format = bin;" "format = ${FORMAT};" text "${text}")
if(DEFINED FILL)
    string(REPLACE "fillval = $00;" "fillval = ${FILL};" text "${text}")
endif()
file(WRITE "${OUT}" "${text}")
