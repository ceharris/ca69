# SB 6809 Mk2 ROM

The monitor ROM of the SB 6809 Mk2 computer, ported from lwasm syntax to
ca65 syntax as an end-to-end test of `ca69` and `ld69` (milestone 3,
task 12; copied with the owner's agreement in review of #19). The test
`ld69_link_mk2` assembles the five modules, links them with `mk2.cfg`,
and compares the image with `mk2.bin`, which lwasm and lwlink built from
the original sources.

## The port

The original is in `../mk2/rom` next to this repository: `monitor.s`,
`acia.s`, `stdio.s`, `registers.s` and `vectors.s`, and the include
files `*.h.s`. Only the syntax changed:

| lwasm | ca65 |
|---|---|
| `name equ value` | `name = value` |
| `section NAME` | `.segment "NAME"` (`ZEROPAGE` with `: direct`) |
| `section NAME,bss` | `.segment "NAME"` (`type = bss` in `mk2.cfg`) |
| `rmb n` | `.res n` |
| `export name` | `.export name` |
| `extern name` in an include file | `.global name` (`.globaldp` for the page-0 registers in `registers.h.s`) |
| `extern name` in `vectors.s` | `.import name` |
| `include`, `includebin` | `.include`, `.incbin` |
| `ifndef` / `endc` | `.ifndef` / `.endif` |
| `name macro` / `endm` | `.macro name` / `.endmacro` |
| `.str "text"` | `.byte "text"` |

An include file's `extern` becomes `.global` because the module that
defines a symbol includes the header that declares it, and ca65 doesn't
allow defining an imported symbol.

`msbasic.s`, the BASIC that `monitor.s` includes as `msbasic.bin`,
isn't copied: `msbasic.bin` here is a 16-byte stand-in, used by both
builds.

## How `mk2.bin` was made

From the original sources, with this directory's `msbasic.bin`, using
lwtools 4.23 as the ROM's `Makefile` does:

```
lwasm --6809 --obj -o monitor.o monitor.s     # likewise acia, stdio,
                                              # registers, vectors
lwlink -s sbmk2.cfg -f ihex -o rom.hex monitor.o acia.o stdio.o vectors.o registers.o
```

with the ROM's `sbmk2.cfg`:

```
section ZEROPAGE load 0x0
section ACIA load 0x200
section DATA load 0x300
section CODE load 0x8100
section BASIC load 0xDB00
section VECTORS load 0xFFF0
```

`rom.hex` was then made into the 32K EEPROM image from $8000 to $FFFF,
with $FF where nothing is loaded (what `mk2.cfg` gives with `fill =
yes, fillval = $FF`):

```
srec_cat rom.hex -intel -crop 0x8000 0x10000 -offset -0x8000 -fill 0xFF 0 0x8000 -o mk2.bin -binary
```

## Fixes to the original

The monitor's `H` command (`ihex_load`, which loads Intel HEX) had never
been used, and couldn't read a standard record. Two lines are fixed, in
this port and in the original sources the reference image is built
from (milestone 4, task 5); both keep their sizes, so no address moves:

- `ldb INPUT_BUF_SIZE` became `ldb #INPUT_BUF_SIZE`: it loaded the byte
  at $0050 as the buffer size, not the constant 80.
- In `@read_byte`, `cmpb #2` / `beq` became `cmpb #2` / `bhs`. `hex2bin`
  returns the number of hex digits in the whole run (which `address_arg`
  relies on, to read odd-length addresses), so for a record, a run of
  digits to its end, it was never exactly 2. A well-formed record's run
  is always even, so `hex2bin` converts two digits at a time; an odd one
  fails its checksum.

(Before the first fix, the reference build also had to force the
original's `ldb INPUT_BUF_SIZE` to `ldb <INPUT_BUF_SIZE`: in its object
mode lwasm assumes no direct page and assembles a constant address
below $100 as extended, where ca69 assumes page 0 until a `.setdp` and
uses direct addressing; docs/PLAN.md, "`.setdp`".)

## From a library

`ld69_link_mk2_lib` is milestone 8's acceptance test: `ar69` puts the
modules other than `vectors.o` in `mk2.lib` (`monitor.o acia.o stdio.o
registers.o`), and `ld69 vectors.o mk2.lib` links every member, since
`vectors.o` imports `monitor` and `acia_isr` and those members import
the rest. In library order they are in the same order as on
`ld69_link_mk2`'s command line, and `vectors.o` has only `VECTORS`, so
the image is `mk2.bin`. Its map, `mk2-lib.map`, is `mk2.map` with the
members named `mk2.lib(monitor.o)` and so on (as ld65 names them) and
`vectors.o` first in the list of modules; the segments and the
addresses of the exports are the same.

## S-records and Intel HEX

The tests `ld69_link_mk2_srec` and `ld69_link_mk2_ihex` link the same
objects with `mk2-srec.cfg` and `mk2-ihex.cfg` (`mk2.cfg` with a
`FILES` section) and compare the output with `mk2.srec` and `mk2.hex`.
Those were made by `ld69` and checked before they were committed by
converting each back to the EEPROM image with SRecord 1.65 and
comparing it with `mk2.bin`:

```
srec_cat mk2.srec -offset -0x8000 -fill 0xFF 0 0x8000 -o back.bin -binary
srec_cat mk2.hex -intel -offset -0x8000 -fill 0xFF 0 0x8000 -o back.bin -binary
cmp back.bin mk2.bin
```

(`srec_cat` warns that `mk2.srec` has no header record: like lwlink,
`ld69` writes no `S0` record; see docs/PLAN.md, "Records".)

## A program for the Mk2's RAM

`hello.s` (linked by `hello.cfg` at $1000, as Intel HEX: `hello.hex`,
checked by `ld69_link_mk2_hello`) prints a message through the ROM's
`cputs`, at its address in `mk2.map`, and returns. `tools/mk2emu`
runs the ROM as `ld69` writes it on an emulated Mk2, loads `hello.hex`
through the monitor's `H` command and calls it; see its README.
