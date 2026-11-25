# Map, label and debug files

Besides the program, `ld69` can write three files about it, each
written only when the link succeeds:

- a **map file** (`-m`), for reading: where everything went;
- a **label file** (`-Ln`), for a monitor, emulator or debugger: the
  address of each name;
- a **debug file** (`--dbgfile`), for a debugger: the program's
  source lines, scopes and symbols, and the bytes each made.

The examples here are from the link in
[Output formats](ld69-outputs.md#an-example):

```
ld69 -C rom.cfg -o rom.s19 -m rom.map -Ln rom.lbl -e reset main.o acia.o
```

## The map file

```
{{#include ../examples/ld69/rom.map}}
```

It has these lists:

- **Modules**: each object file (or library member, as
  `board.lib(acia.o)`), and its pieces of each segment: their offset
  in the segment, size and alignment, and the padding (`Fill`) put
  before them to align them.
- **Segments**: each segment's first and last addresses, size and
  alignment, in address order. A segment with `run` is shown at the
  address it runs at.
- **Exports**, by name and again by value, two to a line, each with
  its value and flags: `R` if something imports it, `L` for a label
  or `E` for a constant, and `A` for the absolute address size or `D`
  for direct. The linker's own symbols are among them.
- **Imports**: each imported name, with the module that exports it,
  and each module that imports it, with the line of the import. The
  linker's symbols are exported by `[linker generated]`. A name
  imported by `-e` or `-u` has no line under it.

Addresses and sizes have 4 hex digits. By default, the map leaves out
empty segments and pieces, and exports nothing imports. `-vm` lists
them all; it does nothing without `-m`.

## The label file

The label file has every exported symbol, the configuration's and the
linker's included, and then the labels of each object assembled with
`-g`, in the order of the objects. The default format is one symbol a
line, `NAME=0xVALUE`:

```
{{#include ../examples/ld69/rom.lbl}}
```

Labels in scopes have their scopes (`print::putc`), and cheap locals
their `@`; a cheap local's name may appear more than once, at
different addresses. Constants (`=`) are in the file only if they are
exported. The format is easy to convert to whatever a tool reads, with
a line or two of a script.

`--label-format vice` writes the same symbols in the format of the
VICE emulator's monitor, which other tools read too:

```
al 000000 .__DPVARS_LOAD__
al 000000 .__DPVARS_RUN__
...
al 00E000 .reset
al 00E035 .acia_init
```

In this format, a label in a scope has its plain name (`.putc` for
`print::putc`).

## The debug file

`--dbgfile` writes a debug file in the text format of cc65's debug
files (version 2.0), which debuggers and emulators for cc65's
programs read. It describes:

- the source files, the modules (objects) and the libraries;
- the segments, with where each was placed and written;
- each source line, with the spans of bytes it made;
- the scopes, and every symbol, with its value, size, and the lines
  that define and use it.

For instance:

```
sym	id=0,name="reset",addrsize=absolute,size=4,scope=0,def=6,ref=0+32,val=0xE000,seg=0,type=lab
```

The lines, scopes and most symbols come from objects assembled with
`-g`; without it, the file has only the files, modules and segments.
Address sizes are `direct` or `absolute`, and the files' modification
times are 0.
