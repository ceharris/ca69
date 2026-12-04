# Check cl69: what it makes, names and deletes, and its errors. Each case
# runs in a new copy of tests/data/cl69 (WORK, in the build tree).
#
#   cmake -DCL69=path/to/cl69 -DDATA=tests/data/cl69 -DWORK=dir
#         -P cl69_check.cmake

set(errors "")

# Run cl69 with the arguments after `expect` in a new copy of the data
# (cl69_again: in the copy as the last run left it); expect is 0 or 1,
# the exit status. Its messages are in ${out}.
function(run fresh expect)
    if(fresh)
        file(REMOVE_RECURSE "${WORK}")
        file(COPY "${DATA}/" DESTINATION "${WORK}")
    endif()
    execute_process(COMMAND "${CL69}" ${ARGN}
        WORKING_DIRECTORY "${WORK}"
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    string(REPLACE ";" " " args "${ARGN}")
    set(case "cl69 ${args}" PARENT_SCOPE)
    set(out "${output}" PARENT_SCOPE)
    if(NOT result EQUAL expect)
        set(errors "${errors}\n  cl69 ${args}: exit status ${result}, not ${expect}:\n${output}" PARENT_SCOPE)
    endif()
endfunction()

function(cl69 expect)
    run(ON ${expect} ${ARGN})
    set(case "${case}" PARENT_SCOPE)
    set(out "${out}" PARENT_SCOPE)
    set(errors "${errors}" PARENT_SCOPE)
endfunction()

function(cl69_again expect)
    run(OFF ${expect} ${ARGN})
    set(case "${case}" PARENT_SCOPE)
    set(out "${out}" PARENT_SCOPE)
    set(errors "${errors}" PARENT_SCOPE)
endfunction()

# The files of WORK that cl69 made (those not in DATA), sorted.
function(made out)
    file(GLOB_RECURSE now RELATIVE "${WORK}" "${WORK}/*")
    file(GLOB_RECURSE before RELATIVE "${DATA}" "${DATA}/*")
    list(REMOVE_ITEM now ${before})
    list(SORT now)
    set(${out} "${now}" PARENT_SCOPE)
endfunction()

# Each check adds to errors what is wrong after the last run.
function(expect_made)
    made(files)
    set(want "${ARGN}")
    list(SORT want)
    if(NOT "${files}" STREQUAL "${want}")
        set(errors "${errors}\n  ${case}: made '${files}', not '${want}'" PARENT_SCOPE)
    endif()
endfunction()

function(expect_message regex)
    if(NOT out MATCHES "${regex}")
        set(errors "${errors}\n  ${case}: no message matching '${regex}' in:\n${out}" PARENT_SCOPE)
    endif()
endfunction()

function(expect_image file hex)
    file(READ "${WORK}/${file}" bytes HEX)
    if(NOT bytes STREQUAL "${hex}")
        set(errors "${errors}\n  ${case}: ${file} is ${bytes}, not ${hex}" PARENT_SCOPE)
    endif()
endfunction()

# main.s calls foo in sub/lib.s; the image is jsr foo, .byte WIDTH,
# then foo: lda #VALUE, rts.
set(image "bd100428860539")
set(flags --asm-define VALUE=5 -I inc)

# Assembled and linked: the output is named after the first file, in its
# directory, and the objects are deleted.
cl69(0 -C cfg/prog.cfg ${flags} main.s sub/lib.s)
expect_made(main)
expect_image(main "${image}")
cl69(0 ${flags} sub/lib.s main.s -C cfg/prog.cfg)
expect_made(sub/lib)
expect_image(sub/lib "860539bd100028")

# -o; --cfg-path; options after the files apply too; -Wa and -Wl split
# at commas; -m and the like go to ld69.
cl69(0 -o prog.bin --cfg-path cfg -C prog.cfg main.s sub/lib.s -Wa -D,VALUE=5,-I,inc
     -m prog.map -Wl --dbgfile,prog.dbg -Ln prog.lbl)
expect_made(prog.bin prog.map prog.dbg prog.lbl)
expect_image(prog.bin "${image}")

# -c keeps each object beside its source; with one source, -o names it.
cl69(0 -c ${flags} main.s sub/lib.s)
expect_made(main.o sub/lib.o)
cl69(0 -c ${flags} -o x.o sub/lib.s)
expect_made(x.o)

# Objects and libraries are linked as given, in order, and kept; --obj
# and --obj-path go to ld69. A listing, for one source.
cl69(0 -c ${flags} sub/lib.s)
cl69_again(0 -C cfg/prog.cfg ${flags} -l main.lst main.s --obj-path sub --obj lib.o)
expect_made(main main.lst sub/lib.o)
expect_image(main "${image}")
cl69_again(0 -C cfg/prog.cfg -o lib-first ${flags} sub/lib.o main.s)
expect_made(lib-first main main.lst sub/lib.o)
expect_image(lib-first "860539bd100028")

# A failed step: cl69 stops, and deletes the objects it made.
cl69(1 -C cfg/prog.cfg ${flags} sub/lib.s bad.s main.s)
expect_message("bad\\.s:2:1: error: unknown instruction 'bad'")
expect_made()
cl69(1 -C cfg/prog.cfg ${flags} sub/lib.s unresolved.s)
expect_message("'nothing' is imported, but nothing exports it")
expect_made()
cl69(1 -c ${flags} sub/lib.s bad.s main.s)
expect_made(sub/lib.o)

# -A: one source, linked with the configuration ca69 writes for its
# blocks, which cl69 deletes; the format by --format, or by -o's
# extension; --fill between blocks. blocks.s has jsr sub, rts at $2000,
# and sub: lda #5, rts at $2006.
set(srec "5331303732303030424432303036333942430d0a533130363230303638363035333930460d0a533930333030303046430d0a")
set(ihex "3a3034323030303030424432303036333943300d0a3a303332303036303038363035333931330d0a3a303030303030303146460d0a")
cl69(0 -A blocks.s)
expect_made(blocks)
expect_image(blocks "bd2006390000860539")
cl69(0 --absolute --fill $FF -o blocks.bin blocks.s)
expect_made(blocks.bin)
expect_image(blocks.bin "bd200639ffff860539")
cl69(0 -A -o blocks.s19 blocks.s)
expect_made(blocks.s19)
expect_image(blocks.s19 "${srec}")
cl69(0 -A -o BLOCKS.SREC blocks.s)
expect_image(BLOCKS.SREC "${srec}")
cl69(0 -A -o blocks.mot blocks.s)
expect_image(blocks.mot "${srec}")
cl69(0 -A -o blocks.hex blocks.s)
expect_image(blocks.hex "${ihex}")
cl69(0 -A -o blocks.ihx blocks.s)
expect_image(blocks.ihx "${ihex}")
cl69(0 -A --format ihex --fill 0xFF -o blocks.out blocks.s)
expect_made(blocks.out)
expect_image(blocks.out "${ihex}")
cl69(0 -A --format bin -o blocks.s19 blocks.s)
expect_image(blocks.s19 "bd2006390000860539")
# -e goes to ld69: the S9 record's address.
cl69(0 -A -o entry.s19 -e 0x2000 blocks.s)
expect_image(entry.s19 "5331303732303030424432303036333942430d0a533130363230303638363035333930460d0a533930333230303044430d0a")
cl69(0 -A -o entry.s19 --entry $2006 blocks.s)
expect_image(entry.s19 "5331303732303030424432303036333942430d0a533130363230303638363035333930460d0a533930333230303644360d0a")

# Without a symbol, -e is -e start, whatever follows it: an option, a
# file, or nothing. entry.s exports start, at $3000; blocks.s doesn't.
set(entry "5331303433303030333939320d0a533930333330303043430d0a")
cl69(0 -A -o entry.s19 -e entry.s)
expect_image(entry.s19 "${entry}")
cl69(0 -A -o entry.s19 entry.s -e)
expect_image(entry.s19 "${entry}")
cl69(0 -A -o entry.s19 --entry -g entry.s)
expect_image(entry.s19 "${entry}")
cl69(1 -A -o entry.s19 -e blocks.s)
expect_message("'start' is imported by -e, but nothing exports it")

# -A with -c only assembles, with -A's segments.
cl69(0 -A -c blocks.s)
expect_made(blocks.o)
# A failed step leaves neither object nor configuration.
cl69(1 -A bad.s)
expect_message("bad\\.s:2:1: error: unknown instruction 'bad'")
expect_made()
# A file where cl69 would write the configuration is left alone.
file(WRITE "${WORK}/blocks.cl69.cfg" "mine")
cl69_again(1 -A blocks.s)
expect_message("cl69: error: 'blocks\\.cl69\\.cfg' is in the way of the linker configuration for -A")
file(READ "${WORK}/blocks.cl69.cfg" mine)
if(NOT mine STREQUAL "mine")
    set(errors "${errors}\n  ${case}: blocks.cl69.cfg was changed")
endif()
expect_made(blocks.cl69.cfg)

# The command line's errors.
cl69(1 -c -o x.o main.s sub/lib.s)
expect_message("cl69: error: -o names one object, but there are 2 sources")
cl69(1 -C cfg/prog.cfg -l x.lst main.s sub/lib.s)
expect_message("cl69: error: -l names one listing, but there are 2 sources")
cl69(1 main.s)
expect_message("cl69: error: no linker configuration \\(use -C file, -A, or -c to assemble only\\)")
cl69(1 -A blocks.s main.s)
expect_message("cl69: error: -A links one source alone \\(with the files it includes\\), but more than one source is given")
cl69(1 -A blocks.s sub/lib.o)
expect_message("cl69: error: -A links one source alone \\(with the files it includes\\), but object files or libraries are given too")
cl69(1 --format srec -C cfg/prog.cfg main.s)
expect_message("cl69: error: --format chooses the output of the configuration that cl69 writes for -A's blocks: it needs -A, and neither -C nor -c")
cl69(1 -A -c --fill 1 blocks.s)
expect_message("cl69: error: --fill chooses the output")
cl69(1 -A --format elf blocks.s)
expect_message("cl69: error: unknown format 'elf' \\(use bin, srec or ihex\\)")
cl69(1 -A --fill 256 blocks.s)
expect_message("cl69: error: invalid fill value '256'")
cl69(1 -C cfg/prog.cfg main.c)
expect_message("cl69: error: don't know what to do with 'main.c'")
cl69(1 -C cfg/prog.cfg -C cfg/prog.cfg main.s)
expect_message("cl69: error: the linker configuration is given twice")
cl69(1 --nonsense main.s)
expect_message("cl69: error: unknown option '--nonsense'")
cl69(1 -c --cpu)
expect_message("cl69: error: --cpu needs a CPU")
cl69(0)
expect_message("cl69: warning: no input files")
expect_made()

if(errors)
    message(FATAL_ERROR "cl69:${errors}")
endif()
