# A small 6809 board

This chapter takes a small program through every step, from its
source to a file to put in the board's ROM: writing the source and the
linker configuration, assembling, reading the listing, linking,
reading the map, making a library, and finding out what went wrong
when a link fails. It assumes the tools are installed (see
[Building and installing](installing.md)) and that you know some 6809
assembly language. The other chapters say more about each step.

## The board

The board is a simple one, of the kind many people build:

| Addresses | |
|---|---|
| `$0000`–`$7FFF` | 32K of RAM |
| `$A000`–`$A001` | a 6850 ACIA, the serial port to a terminal |
| `$E000`–`$FFFF` | 8K of ROM, holding the program, with the 6809's reset vector at `$FFFE` |

The program greets whoever is at the terminal, then sends back each
character typed, so that they see what they type.

## The project

The project is four files, which are in the manual's source, in
`docs/manual/examples/start`:

| File | |
|---|---|
| `board.inc` | the board's addresses, which both modules include |
| `serial.s` | a module of routines that use the ACIA |
| `hello.s` | the program |
| `board.cfg` | the linker configuration: the board's memory |

The serial routines are a module of their own, assembled apart from
the program, so that other programs for the board can use them too.

## The board's addresses

```ca69
{{#include ../examples/start/board.inc}}
```

`=` defines a constant: a name for a number. Constants take no space
in the program. `;` starts a comment, and `$` a hexadecimal number.

## The serial module

```ca69
{{#include ../examples/start/serial.s}}
```

- `.include "board.inc"` reads `board.inc` here, so its names can be
  used.
- `.export` makes the four routines' labels known to other modules.
  Labels that aren't exported, such as `@wait`, are this module's
  alone.
- `%` starts a binary number.
- `.code` puts what follows in the segment `CODE`, where code goes.
  The linker decides where `CODE` goes in memory; the module doesn't
  say.
- A label is a name and a colon. One that starts with `@`, a *cheap
  local*, is known only from the label before it to the next, so each
  routine can have its own `@wait` or `@done`.
- `sta ACIA_STATUS` uses extended addressing, since the ACIA's address
  is above `$FF`. ca69 chooses the addressing mode from the address.

## The program

```ca69
{{#include ../examples/start/hello.s}}
```

- `.import` names the routines this module uses from another.
- The code goes in `CODE`, the greeting in `RODATA` (read-only data),
  and the address of `reset` in a segment called `VECTORS`, which the
  configuration puts at `$FFFE`, where the 6809 reads its reset
  vector. When the board is switched on, the 6809 starts at `reset`.
- `.byte` puts bytes: the greeting's characters, the two constants,
  and the 0 that `serial_puts` stops at.

## The linker configuration

```ld69-config
{{#include ../examples/start/board.cfg}}
```

- `MEMORY` lists the board's memory. RAM is written to no file
  (`file = ""`); the ROM goes to the output file, `%O`, which `ld69`'s
  `-o` names.
- `SEGMENTS` says which memory each segment goes in, in order: `CODE`
  first in the ROM, then `RODATA` after it, and `VECTORS` at `$FFFE`.
  `BSS`, for variables in RAM, is there for programs that have any;
  `optional = yes` lets this one leave it out. A segment that a module
  has and the configuration doesn't place is an error.
- `FILES` says the output is S-records, a text format that EPROM
  programmers and monitors read.

[The configuration file](ld69-config.md) describes every attribute.

## Assembling

Each module is assembled on its own:

```
ca69 serial.s                 # writes serial.o
ca69 hello.s                  # writes hello.o
```

An object file holds a module's code, with the addresses that depend
on where the linker puts it left to fill in. If a line has a mistake,
`ca69` says where, and writes no object file. Had line 8 of `hello.s`
said `#gretting`:

```
hello.s:8:18: error: undefined symbol 'gretting'
```

## The listing

`-l` writes a listing as well, showing what each line assembled to:

```
ca69 -l serial.lst serial.s
```

Here is its start (its first line names ca69 and its version):

```
{{#include ../examples/start/serial.lst:4:36}}
```

The first column is the address, and the `r` after it means
*relocatable*: it is an offset in `CODE`, which the linker will move to
wherever it places this module's code. The `1` or `2` is the include
depth, 2 for the lines of `board.inc`. Then come the bytes each line
made, and the line itself. `B7 A0 00` is `sta` (`$B7`) with the
ACIA's address, `$A000`.

## Linking

```
ld69 -C board.cfg -o hello.s19 -m hello.map hello.o serial.o
```

`ld69` reads the configuration and the two object files, places the
segments, fills in the addresses, and writes `hello.s19`:

```
{{#include ../examples/start/hello.s19}}
```

Each `S1` line is a record of up to 16 bytes, after their address:
the code from `$E000`, then the greeting, and the reset vector at
`$FFFE`, which holds `$E000`. The `S9` line ends the file. An EPROM
programmer, or a monitor's loader, puts each byte at its address.

## The map

`-m hello.map` wrote a map of where everything went:

```
{{#include ../examples/start/hello.map}}
```

- The **modules list** shows each module's part of each segment:
  `hello.o`'s code is the first `$1E` bytes of `CODE`, and
  `serial.o`'s follows it, at offset `$1E`.
- The **segment list** shows where each segment went: `CODE` from
  `$E000` to `$E04A`, `RODATA` after it, `VECTORS` at `$FFFE`.
- The **exports** are the exported labels, with their addresses:
  `serial_init` ended up at `$E01E`, `$1E` bytes into `CODE`.
- The **imports** list which module uses each name, and where.

[Map, label and debug files](ld69-maps.md) describes the map in full.

## A library

The serial routines will be wanted by every program for the board. A
library holds such modules, and the linker takes from it only those a
program needs:

```
ar69 r board.lib serial.o     # makes board.lib, with serial.o in it
ld69 -C board.cfg -o hello.s19 hello.o board.lib
```

This makes the same `hello.s19` as before. As more modules go into
the library (a timer, a keypad), each program still gets only the ones
it imports from.

## When a link fails

The order of the files matters. With the library first,

```
ld69 -C board.cfg -o hello.s19 board.lib hello.o
```

fails:

```
hello.s:3:17: error: 'serial_init' is imported, but nothing exports it
```

and the same for the other three routines. Does the library have
them? `od69` prints what an object file or library holds, and for a
library it starts with each member and what it exports:

```
{{#include ../examples/start/board.od69:1:1}}
```

So the routines are there. The linker searches a library when it comes
to it in the list of files, for what the files before it need; with
the library first, nothing needed it yet. Put the library after
`hello.o`, as above, and the link works.

`od69` is the tool for this kind of question: what a module exports
and imports, which bytes it made, and what it left for the linker.
[od69, the object file dumper](od69.md) explains its output.

## Into the ROM

The S-records hold only the bytes the program has. An EPROM
programmer that wants a whole image instead takes a binary file. Change
the configuration's ROM area and its file's format:

```ld69-config
MEMORY {
    RAM: start = $0000, size = $8000, file = "";
    ROM: start = $E000, size = $2000, file = %O, fill = yes, fillval = $FF;
}
...
FILES {
    %O: format = bin;
}
```

and link with `-o hello.bin`. The file is the ROM's 8192 bytes, from
`$E000` to `$FFFF`, with `$FF`, an EPROM's blank value, where the
program has nothing.

## Where next

- For a program to load into the board's RAM through a monitor, or to
  try something out, a configuration can be more than you need:
  [`cl69 -A`](cl69.md#a-program-without-a-configuration--a) builds a
  source whose `.org`s say where everything goes, with one command:
  `cl69 -A -o test.s19 test.s`.
- [The source](ca69-source.md) and the chapters after it describe what
  a ca69 source can hold: macros, conditional assembly, structures,
  scopes.
- [Instructions and operands](ca69-instructions.md) describes the
  operands, and how ca69 chooses an addressing mode, including direct
  addressing, which this program didn't use.
- [Output formats](ld69-outputs.md) has a larger ROM for the same
  board, which keeps variables in RAM and copies their first values
  there from ROM.
