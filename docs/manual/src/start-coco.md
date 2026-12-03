# Extended BASIC on the CoCo

The Tandy Color Computer, the CoCo, ran Microsoft's BASIC from ROM:
Color BASIC, 8K at `$A000`, and Extended Color BASIC, 8K at `$8000`,
which adds graphics, sound and more to it. Their sources, as
reconstructed in the "Unravelled" books, are on GitHub, written for
a09, a 6809 assembler. This chapter translates them with `tr69`,
assembles and links them into the two ROM images, and runs them in
XRoar, an emulator of the CoCo.

It is brief: [A small 6809 board](start-board.md) explains each step
in detail, and [tr69, the translator](tr69.md) the translation. It
assumes the tools are installed (see [Building and
installing](installing.md)), with `git`, and XRoar
(`xroar.org`; `brew install xroar` on macOS).

## The sources

The sources are in `github.com/tomctomc/coco_roms`:

```
git clone https://github.com/tomctomc/coco_roms.git
cd coco_roms
```

The repository doesn't state a license, and the code is Microsoft's
and Tandy's, so none of it is in this manual or in ca69's source. Its
files:

| File | |
|---|---|
| `cocodefs.asm` | the CoCo's memory map: BASIC's variables in RAM, and the addresses of the ROMs and the I/O |
| `bas.asm` | Color BASIC, versions 1.0 to 1.3 and 2.0 |
| `extbas.asm` | Extended Color BASIC, versions 1.0, 1.1 and 2.0 |
| `disk.asm` | Disk Extended Color BASIC, versions 1.0 and 1.1 |
| `supbas.asm` | Super Extended Color BASIC, for the CoCo 3 |

Each source holds every version of its ROM, chosen by `if`s on a
symbol that a09's `-D` gives: `VERBAS=13` for Color BASIC 1.3, say.
This chapter builds the pair of ROMs in the CoCo 2: Color BASIC 1.3
and Extended Color BASIC 1.1.

## Translating

```
tr69 --dialect a09 -D VERBAS=13 -D VEREXTBAS=11 -o basic.s cocodefs.asm bas.asm extbas.asm
```

`tr69` reads the three files as one source, as a09 reads the files on
its command line, so that `bas.asm` can use `cocodefs.asm`'s names and
`extbas.asm` can use Color BASIC's. The `-D` values decide the `if`s:
`basic.s` has the lines of these two versions, and the lines of the
others as comments, with the `if`, `else` and `endif` lines.

`basic.s` is an ordinary ca69 source of about 10,000 lines. Each of
the sources' `ORG`s starts a segment of its own, named after its
address:

| Segment | From | |
|---|---|---|
| `ORG_0000` | `cocodefs.asm` | BASIC's variables in RAM, which make no bytes |
| `ORG_8000` | `cocodefs.asm` | the ROMs' and the I/O's addresses, which make no bytes either |
| `ORG_A000` | `bas.asm` | Color BASIC |
| `ORG_8000_2` | `extbas.asm` | Extended Color BASIC, the second segment at `$8000` |

## Assembling

```
ca69 basic.s
```

writes `basic.o`, both ROMs in one module.

## Linking

XRoar loads each ROM from a binary file of its own, the ROM's 8192
bytes. This configuration, `coco.cfg`, puts each ROM's segment in a
memory area of its own, written to its own file, and the two segments
that make no bytes in memory areas written to none:

```ld69-config
{{#include ../examples/coco/coco.cfg}}
```

A memory area's file is written in the default format, a binary
file; `fill = yes` writes the whole area even where its segment
stops short of the end (these two fill their ROMs exactly).

```
ld69 --config coco.cfg basic.o
```

writes `bas13.rom` and `extbas11.rom`. They are byte for byte the
ROMs Tandy shipped, which XRoar recognizes: it names them as it
starts (as "Extended Colour BASIC 1.1 (Tandy)" and "Colour BASIC 1.3
(Tandy)").

`tr69 --ld-config FILE` writes a configuration for a translation
too, but one for S-records, with each `ORG` block at its address; a
configuration written for the machine, as here, is the usual next
step.

## Running

```
xroar -machine coco2bus -bas bas13.rom -extbas extbas11.rom
```

starts a CoCo 2 (`coco2bus` is XRoar's name for the American CoCo 2B)
with the two ROMs. Its screen shows:

```
EXTENDED COLOR BASIC 1.1
COPYRIGHT (C) 1982 BY TANDY
UNDER LICENSE FROM MICROSOFT

OK
```

Extended BASIC is running. Type a line of it and a short program:

```
PRINT HEX$(49152)+"!",2+2
C000!            4
OK
10 FOR I=1 TO 3:PRINT I*I;:NEXT
RUN
 1  4  9
OK
```

`HEX$` is one of Extended BASIC's functions: with Color BASIC alone
(`-no-extbas` instead of `-extbas extbas11.rom`), the same line gives
`?FC ERROR`.

## Other versions

The other versions build the same way, with other values: `VERBAS`
is 10, 11, 12, 13 or 20, and `VEREXTBAS` 10, 11 or 20. Disk BASIC
reads `disk.asm` after the three files (`-D VERDISK=10` or `11`), for
the disk controller's ROM at `$C000`, and the CoCo 3's
Super Extended BASIC reads `supbas.asm` (`-D COCOPAL=0`, or `1` for
the PAL machine). The CoCo 3 loads its three ROMs as one 32K image,
`$8000` to `$FFFF`: a configuration with one memory area for all three
segments writes it. Every version builds through `tr69` to the bytes
of the original ROM.

`basic.s` is yours to change: assemble and link it again, and run the
ROMs that result.
