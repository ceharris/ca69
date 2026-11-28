# The configuration file

The configuration file tells `ld69` about the machine a program is
for: what memory it has, which segments go where in it, and what
files to write. It is written as ld65's are. This one is for an 8K ROM
at `$E000` on a board with RAM from `$0000` to `$7FFF`:

```ld69-config
{{#include ../examples/ld69/rom.cfg}}
```

It is linked with the two modules shown in
[Output formats](ld69-outputs.md#an-example).

## Syntax

The file is made of sections: `MEMORY`, `SEGMENTS`, `SYMBOLS`,
`FEATURES` and `FILES`. Each holds entries, and each entry is a name,
a colon, its attributes, and a semicolon:

```ld69-config
SEGMENTS {
    CODE: load = ROM, type = ro;
}
```

- Section, attribute and value words (`MEMORY`, `start`, `yes`, `ro`)
  may be written in any case. The names of memory areas, segments and
  symbols are case-sensitive.
- Commas between attributes may be left out.
- `#` starts a comment, which runs to the end of the line.
- Sections may come in any order, and more than once; a segment may
  name a memory area defined further on.
- Strings are in double quotes, with no escapes.
- Yes-or-no attributes take `yes` or `no` (or `true` or `false`).

### Values

A number is decimal, `$` and hex digits, or `%` and binary digits. A
value may be an expression, with `+`, `-`, `*`, `/`, parentheses, and
the names of symbols: those of the `SYMBOLS` section, those `-D`
defines, the linker's own (such as `__STACK_TOP__` below), and objects'
exported constants. A value may name a symbol defined anywhere, so
long as the symbol doesn't depend on where the linker places things;
an address in the program can't decide the size of the memory it is
placed in.

Two names stand for values from the command line:

- `%O` is the output file `-o` names, where a file name goes.
- `%S` is the start address: `-S`'s, or else the `STARTADDRESS`
  feature's, or else `$200`.

## MEMORY

Each entry is a memory area: a range of addresses that segments are
placed in.

| Attribute | |
|---|---|
| `start` | The first address. Needed. |
| `size` | The number of bytes. Needed. The area must end by `$FFFF`. |
| `file` | The file the area's contents are written to: `%O` (the default), a name in quotes, or `""` for none, as for RAM. |
| `fill` | `yes` to write the whole area, padded to its size, rather than stopping after its last segment. |
| `fillval` | The byte that fills gaps and uninitialized space, 0 by default. |
| `type` | `ro` or `rw`, accepted and not used. |
| `define` | `yes` to define symbols for the area (below). |

Areas that write to the same file are written one after another, in
the order the configuration lists them. Each starts at its own start
address, so in a binary image an area's first byte is at the file's
start or straight after the area before.

## SEGMENTS

Each entry places a segment of the objects in memory. The objects'
pieces of a segment are joined, in the order of the files on the
command line, and the segments that go in an area are placed one
after another in the order the configuration lists them.

| Attribute | |
|---|---|
| `load` | The memory area the segment's bytes are stored in. Needed. |
| `run` | The memory area the segment runs in, if not where it is stored (below). |
| `type` | `ro` (read-only), `rw` (read and write, the default), or `bss` (uninitialized: having bytes with contents is an error). |
| `start` | The address to place the segment at. |
| `offset` | Place the segment at this offset from the start of its area. |
| `align` | Start the segment at a multiple of this power of two. |
| `align_load` | With `run`, align the segment's place in its load area. |
| `fillval` | The byte for the uninitialized space inside the segment, by default its load area's. |
| `optional` | `yes` if objects may have no such segment. Otherwise its absence is an error. |
| `define` | `yes` to define symbols for the segment (below). |

A segment the objects have that the configuration doesn't place is an
error, and so is one that doesn't fit in its area or that overlaps the
one before it. A direct segment (`.segment "NAME": direct` in the
source) must stay within one 256-byte page.

### Code that runs in another place

A segment with `run` is stored in its `load` area, but assembled and
linked for its `run` area: its labels have addresses there. This is
how initialized variables work in a ROM: `DATA` is stored in the ROM,
after the code, and the program copies it to RAM when it starts. The
linker's symbols for the segment give the copy's source, destination
and size:

```ca69
        ldx     #__DATA_LOAD__   ; where DATA is in the ROM
        ldy     #__DATA_RUN__    ; where it runs, in RAM
        ldu     #__DATA_SIZE__
```

The segment takes up space in both areas.

### The linker's symbols

`define = yes` on a segment defines these, for the program to import:

| Symbol | Value |
|---|---|
| `__NAME_LOAD__` | the address the segment is stored at |
| `__NAME_RUN__` | the address it runs at (the same, without `run`) |
| `__NAME_SIZE__` | its size in bytes |

and on a memory area:

| Symbol | Value |
|---|---|
| `__NAME_START__` | the area's first address |
| `__NAME_SIZE__` | its size |
| `__NAME_LAST__` | the address after its last segment |
| `__NAME_FILEOFFS__` | the offset of its contents in its file |

## SYMBOLS

Each entry defines or imports a symbol:

```ld69-config
SYMBOLS {
    __STACK_TOP__: type = weak, value = $8000;
    VERSION:       type = export, value = 3;
    putc:          type = import;
}
```

| Attribute | |
|---|---|
| `type` | `export` defines the symbol, as an object's export would. `weak` defines it unless `-D` or an object defines it, so it gives a default the program or the command line can change. `import` requires an object to export it, as `-u` does. Needed. |
| `value` | The value, for `export` and `weak`. |
| `addrsize` | `direct` or `absolute` (`abs`), the default. |

## FEATURES

```ld69-config
FEATURES {
    STARTADDRESS: default = $1000;
}
```

`STARTADDRESS` gives `%S` its default, for the configuration after it,
when there is no `-S`.

## FILES

Each entry gives a file's format:

```ld69-config
FILES {
    %O:        format = srec;
    "rom.bin": format = bin;
}
```

The formats are `bin` (or `binary`, the default), `srec`, `ihex` and
`flex`.
Each file named must be one that a memory area writes to.
[Output formats](ld69-outputs.md) describes them.
