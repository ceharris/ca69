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

# The command line's errors.
cl69(1 -c -o x.o main.s sub/lib.s)
expect_message("cl69: error: -o names one object, but there are 2 sources")
cl69(1 -C cfg/prog.cfg -l x.lst main.s sub/lib.s)
expect_message("cl69: error: -l names one listing, but there are 2 sources")
cl69(1 main.s)
expect_message("cl69: error: no linker configuration \\(use -C file, or -c to assemble only\\)")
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
