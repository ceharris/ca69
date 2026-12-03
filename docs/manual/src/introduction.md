# Introduction

ca69 is a suite of tools for writing programs for the Motorola 6809
and the Hitachi 6309 on a modern computer: an assembler, a linker, and
the tools that go with them. It runs on macOS, Linux and Windows (under
WSL2), and makes images to put in a ROM or to load into a machine's
memory.

| Tool | What it does |
|---|---|
| `ca69` | The assembler. It reads a source file and writes an object file, whose code is not yet at its final addresses. |
| `ld69` | The linker. It reads object files and libraries, places their code in memory as a configuration file describes, and writes the program: a binary image, S-records or Intel HEX. It can also write a map file, a label file for an emulator or monitor, and a debug file. |
| `cl69` | The driver. It assembles sources with `ca69` and links them with `ld69` in one command. |
| `ar69` | The librarian. It collects object files into a library, from which `ld69` links only the modules a program needs. |
| `od69` | The object file dumper. It prints what an object file or library holds, for when you need to see what the assembler made. |
| `tr69` | The translator. It turns a source written for a legacy 6809 assembler into a ca69 source that makes the same bytes. |

## ca69 and ld69

ca69 and ld69 follow ca65 and ld65, the assembler and linker of the
[cc65](https://cc65.github.io/) suite for the 6502, as they are in
cc65 2.19. If you know those, you know most of these:

- A ca69 source is written in ca65's syntax: the same directives
  (`.segment`, `.byte`, `.macro`, `.proc`, `.struct`, `.if`, ...), the
  same expressions and operators, the same kinds of label (cheap
  locals such as `@loop`, and unnamed labels, `:` with `:+` and `:-`),
  and the same scopes. Only the instructions are the 6809's and the
  6309's, written as in Motorola's and Hitachi's datasheets.
- An `ld69` [configuration file](ld69-config.md) is written as ld65's is: memory areas
  in `MEMORY`, the segments placed in them in `SEGMENTS`, and
  `SYMBOLS`, `FEATURES` and `FILES`.
- `ar69` makes libraries as `ar65` does, and `od69` does what `od65`
  does.

Where ca69 does something differently, its chapters say so, and each
of the parts on `ca69` and `ld69` ends with a chapter that lists the
differences. One example: `.org` applies to the segment it is in,
where ca65 by default carries it from one segment to the next.

The object files and libraries are ca69's own; ld65 can't read them,
and ld69 can't read ca65's. The formats are given in the appendices,
for those writing tools that read them.

## How the tools work together

A program's source is usually several files, each assembled on its
own:

```
ca69 main.s            # writes main.o
ca69 serial.s          # writes serial.o
ld69 --config board.cfg -o program.s19 main.o serial.o
```

Each source puts its code and data in *segments*: `CODE`, `RODATA`,
`DATA`, `BSS`, or any others it names. The assembler doesn't decide
where a segment goes in memory. That is the linker's job: the
configuration file says what memory the machine has, which segments go
in which part of it, and what files to write. So a source written once
can be linked for machines with different memory maps, and a module
can be shared between programs, or put into a library with `ar69`.

A source can also give its code a fixed address with `.org`, which is
how a single-file program for a known machine is often written. The
linker still places the segment it is in, and writes the image.

`tr69` comes in before all of this, when a program was written for an
older assembler, such as the Motorola freeware assembler `as9` or
TSC's FLEX assembler `ASMB`. It
writes a ca69 source, and a configuration that puts each block of code
at the address the original gave it. `ca69 --dialect` does the same
translation as it reads the source, for assembling the original
directly.

## Reading this manual

- **Installing** says how to build the tools from their source and
  install them.
- **Getting started** ([A small 6809 board](start-board.md)) takes a
  small program for a 6809 board through
  every step: writing the source and the linker configuration,
  assembling, linking, reading the listing and the map, making a
  library, and looking inside an object file. [Extended BASIC on the
  CoCo](start-coco.md) builds the Tandy Color Computer's BASIC ROMs
  from their a09 sources with `tr69`, and runs them in an emulator.
- **ca69, the assembler** and **ld69, the linker** describe each tool
  in full: how to run it, what it reads, and what it writes. The
  chapter [Directives](ca69-directives.md) lists every directive ca69 knows.
- **The other tools** describes [`cl69`](cl69.md), [`ar69`](ar69.md), [`od69`](od69.md) and [`tr69`](tr69.md).
- The **Appendices** give the formats of the object files and the
  libraries.

This manual is online at <https://ceharris.github.io/ca69/>, and
there as a PDF, <https://ceharris.github.io/ca69/ca69-manual.pdf>.

In the examples, a number written `$FF` is hexadecimal, as in the
sources, and `%1010` is binary. Commands are shown as typed at a
shell, with the files they write in comments.
