# ca69 object file format

Version 1.0. Written by `ca69`, read by `ld69` and `od69`. The design
decisions behind it are in `PLAN.md` ("Object file format"); this file is
the specification. `src/common/objfile.c` implements it.

An object file holds the code of one assembled source file: its segments
(bytes, some of which may be uninitialized, plus fixups for the values
the linker fills in), the symbols it imports, the symbols it exports,
the assertions the linker checks, and (with `ca69 -g`) debug
information: its symbols, lines, scopes and source files.

## Conventions

- All integers are little-endian: `u8`, `u16`, `u32`, and `i32` (two's
  complement).
- A *string* is a `u32` index into the string table.
- A *position* is a source position, 12 bytes: `file` (`u32`: 0 for none,
  otherwise 1 + an index into the file table), `line` (`u32`, 1-based, 0
  if unknown) and `col` (`u32`, 1-based, 0 if unknown).
- An *address size* is a `u8`: 0 for absolute, 1 for direct (milestone 3).
- A *count* is a `u32` giving the number of entries that follow.

## Layout

```
header       magic, version, section count
directory    one entry per section
sections     in any order, at the offsets the directory gives
```

### Header (12 bytes)

| Offset | Type | Contents |
|---|---|---|
| 0 | 4 bytes | magic: `C` `A` `6` `9` (`43 41 36 39`) |
| 4 | `u16` | major version: 1 |
| 6 | `u16` | minor version: 0 |
| 8 | `u32` | number of sections in the directory |

A reader rejects a file with another major version. A higher minor
version only adds sections, which a reader that doesn't know them skips.

### Directory

One 12-byte entry per section, following the header:

| Type | Contents |
|---|---|
| `u32` | section id |
| `u32` | offset of the section from the start of the file |
| `u32` | size of the section in bytes |

Sections must lie within the file. A section id may appear at most once.
A section that is absent is the same as one with no entries. Ids not
listed below are skipped.

| Id | Section |
|---|---|
| 1 | strings |
| 2 | files |
| 3 | segments |
| 4 | imports |
| 5 | exports |
| 6 | assertions |
| 7 | symbols (debug information) |
| 8 | lines (debug information) |
| 9 | scopes (debug information) |
| 10 | file sizes (debug information) |

Each section's entries must fill it exactly.

### Strings (id 1)

A count, then for each string: its length (`u32`) and its bytes, with no
terminator. Strings may not contain NUL bytes. Strings are numbered from
0 in the order they appear.

### Files (id 2)

A count, then for each source file a string: its name, as given to
`ca69`. Positions refer to these files, numbered from 1. The first is
the source file assembled, which `ca69` always writes, even if no
position names it (the linker's debug file names each module's main
file).

### Segments (id 3)

A count, then for each segment, numbered from 0:

| Type | Contents |
|---|---|
| string | name: not empty, unique in the file |
| address size | absolute or direct |
| `u8` | flags: 0 (others reserved) |
| `u16` | reserved: 0 |
| `u32` | alignment: a power of two, at least 1 |
| `u32` | size in bytes, at most 65536 |
| count | runs of initialized bytes, then each run as below |
| count | fixups, then each fixup as below |

A run gives the contents of part of the segment:

| Type | Contents |
|---|---|
| `u32` | offset of its first byte in the segment |
| `u32` | length: at least 1 |
| `length` bytes | contents; bytes that fixups fill in are 0 |

Runs lie within the segment, in order of offset, without overlapping (a
run may start where the previous one ends). Bytes in no run are
uninitialized (`.res` and `.align` without a fill value): the linker
gives them its memory area's fill value, and a segment made only of
them takes no space in the file however large it is.

A fixup is a value the linker computes and stores in the segment:

| Type | Contents |
|---|---|
| `u32` | offset of the value in the segment |
| `u8` | kind (below) |
| position | where the operand is in the source |
| expression | its value (below) |

The value must lie within one run of initialized bytes.

| Kind | Name | Width | Stores | Accepts |
|---|---|---|---|---|
| 1 | `BYTE` | 1 | 8 bits | -128 to 255 |
| 2 | `SBYTE` | 1 | 8 bits | -128 to 127 |
| 3 | `WORD` | 2 | 16 bits | -32768 to 65535 |
| 4 | `WRAP16` | 2 | 16 bits | any value, modulo 65536 |
| 5 | `LONG` | 4 | 32 bits | any value |
| 6 | `OFFSET5` | 1 | the low 5 bits of the byte, keeping the other 3 | -16 to 15 |
| 7 | `DIRECT` | 1 | the low 8 bits | 0 to 65535 |

Values of more than one byte are stored big-endian, as the 6809 reads
them. A value outside the range its kind accepts is a link error.
Relative operands (branches, `n,PCR`) are expressions like any other:
`target - (segment + offset of the next byte)` with kind `SBYTE` or
`WRAP16`.

### Imports (id 4)

A count, then for each imported symbol, numbered from 0:

| Type | Contents |
|---|---|
| string | name: not empty, unique among the imports |
| address size | |
| position | of its `.import` |

### Exports (id 5)

A count, then for each exported symbol:

| Type | Contents |
|---|---|
| string | name: not empty, unique among the exports |
| address size | |
| `u8` | kind: 1 for a label (`name:`), 2 for a constant (`name = value`); others reserved |
| position | where it is defined |
| expression | its value |

### Assertions (id 6)

A count, then for each assertion, in source order:

| Type | Contents |
|---|---|
| `u8` | kind: 1 for an expression, 2 for a page (others reserved) |
| `u8` | action: 1 for an error, 2 for a warning |
| `u16` | reserved: 0 |
| position | of its expression in the source |
| expression | its value |

then for kind 1:

| Type | Contents |
|---|---|
| string | its message; empty for none |

and for kind 2, which `ca69` writes for `.setdp`:

| Type | Contents |
|---|---|
| string | the segment whose page it is; empty for a page given as a number |
| `u32` | without a segment, the page: 0 to 255; with one, 0 |

The linker evaluates each assertion once segments are placed. A kind 1
assertion whose value is 0 has failed, and is an error or a warning as
its action says, with its message, or "assertion failed" if it has
none. A kind 2 assertion has failed unless its value is an address
(0 to 65535) in the page: the page given, or the one the segment
starts in. The segment must be in the linker's configuration, and
direct. A failed error makes the link fail.

### Debug information (ids 7 to 10)

Written only by `ca69 -g` (`--debug-info`); without it the four
sections are absent. Each is written only if it has entries. The
linker uses the labels for its label file (`ld69 -Ln`), and all of it
for its debug file (`--dbgfile`, cc65's format).

A *span* is 12 bytes: `u32` segment (an index into the segments), `u32`
offset in it and `u32` size, at least 1; the bytes must lie within the
segment. A *span list* is a count, then the spans. A *line list* is a
count, then each line as a `u32` index into the lines.

#### Symbols (id 7)

A count, then for each symbol of the source, numbered from 0, in the
order their names first appear in it: labels, constants (`=`, `.set`,
the members of a `.struct`, `.union` or `.enum`, `-D`'s) and imports.
Unnamed labels aren't written, nor imports the imports section hasn't
got (ones nothing used). A variable (`.set`) is one symbol, with its
last value and the lines of all its definitions, as in ca65.

| Type | Contents |
|---|---|
| string | name: not empty; its own, without the names of its scopes; a cheap local with its `@` (`@c`) |
| `u8` | kind: 1 for a label, 2 for a constant, 3 for an import |
| address size | as an export's would be: declared, or its value's |
| `u8` | flags: bit 0 exported, bit 1 has a value (others reserved: 0); an import has no value |
| `u8` | reserved: 0 |
| `u32` | scope: an index into the scopes |
| `u32` | parent: for a cheap local, 1 + the index of the label or constant it belongs to (the one whose definition started its scope); 0 for none |
| `u32` | size in bytes: a label's is the bytes its line made, a structure member's the member's; 0 for none |
| position | where it is defined (an import: its `.import`) |
| line list | the lines defining it |
| line list | the lines referring to it (`.export` and `.global` count) |

then for an import:

| Type | Contents |
|---|---|
| `u32` | an index into the imports |

and for a label or constant that has a value (flag bit 1):

| Type | Contents |
|---|---|
| expression | its value: a label's a segment + an offset, or a constant in an `.org` region |

A constant whose value names an import the imports section hasn't got
has no value, so `-g` doesn't add imports.

#### Lines (id 8)

A count, then for each line that made bytes, or defines or refers to a
symbol, numbered from 0:

| Type | Contents |
|---|---|
| position | its file and line (column 0) |
| `u8` | type: 0 for a line of a file or of a `.repeat`'s body, 2 for a line of a macro's body |
| `u8` | reserved: 0 |
| `u16` | reserved: 0 |
| `u32` | count: for type 2, the macro expansions open, its own included; for type 0, the `.repeat`s open (0 for a file's line) |
| span list | the bytes it made: one span in each segment each time it was being read |

These are ca65's line records. While a statement is assembled, these
lines are active and get its bytes: the line of the innermost file
being read (a line that calls a macro, or ends a `.repeat`, has all
the expansion's bytes), the line of the body that each macro
expansion being read is at, and that of each `.repeat`. A line is its
file, line, type and count: a body line read in two expansions is one
line, with a span for each.

#### Scopes (id 9)

A count, then for each scope, numbered from 0; scope 0 is the file's,
and each other scope is in one before it:

| Type | Contents |
|---|---|
| string | name: empty for the file's scope and anonymous ones |
| `u8` | kind: 0 for the file's, 1 for `.scope`, 2 for `.proc`, 3 for `.struct` or `.union`, 4 for `.enum` |
| `u8` | reserved: 0 |
| `u16` | reserved: 0 |
| `u32` | parent: 1 + the index of the scope it is in; 0 for the file's |
| `u32` | size in bytes: for a `.scope` or `.proc`, the bytes it put in the segment it opened in; for a structure, its size; for the file's, the bytes of `CODE`; 0 for an enum |
| `u32` | 1 + the index of the symbol naming it (a `.proc`'s label), or 0 |
| span list | the bytes made in it: one span in each segment |

#### File sizes (id 10)

A count, then for each source file read (the main file, those it
includes, and those read by `.incbin`):

| Type | Contents |
|---|---|
| `u32` | the file: 1 + an index into the file table |
| `u32` | its size in bytes (a translated source's, `ca69 --dialect`: the original's) |

## Expressions

An expression is a tree, written in prefix order: a `u8` tag, then the
tag's operands. Values are 32-bit integers with the arithmetic of ca69
expressions (`PLAN.md`, "Expressions"): it wraps modulo 2^32, division
truncates toward zero, and comparisons and boolean operators give 1 or 0.
Division or modulo by zero is a link error.

| Tag | Node | Operands |
|---|---|---|
| `01` | constant | `i32` |
| `02` | imported symbol | `u32`: an index into this file's imports |
| `03` | segment | `u32`: an index into this file's segments; its value is the address where this file's part of that segment is placed |
| `10` | negation | one expression |
| `11` | bitwise not (`~`) | one expression |
| `12` | boolean not (`!`) | one expression |
| `13` | `.lobyte` | one expression |
| `14` | `.hibyte` | one expression |
| `15` | `.bankbyte` | one expression |
| `16` | `.loword` | one expression |
| `17` | `.hiword` | one expression |
| `20` | `*` | two expressions, left then right |
| `21` | `/` | two expressions |
| `22` | `.mod` | two expressions |
| `23` | `&` | two expressions |
| `24` | `^` | two expressions |
| `25` | `<<` | two expressions |
| `26` | `>>` | two expressions |
| `27` | `+` | two expressions |
| `28` | `-` | two expressions |
| `29` | `\|` | two expressions |
| `2A` | `=` | two expressions |
| `2B` | `<>` | two expressions |
| `2C` | `<` | two expressions |
| `2D` | `>` | two expressions |
| `2E` | `<=` | two expressions |
| `2F` | `>=` | two expressions |
| `30` | `&&` | two expressions |
| `31` | `.xor` | two expressions |
| `32` | `\|\|` | two expressions |
| `33` | `.min` | two expressions |
| `34` | `.max` | two expressions |

Expressions may be nested at most 1000 deep; a reader rejects deeper
ones.
