# Output formats

Each memory area with a `file` is written to that file, in the file's
format, which the configuration's `FILES` section gives:

| Format | |
|---|---|
| `bin` (or `binary`) | A raw image: the bytes, from the area's first address. The default. |
| `srec` | Motorola S-records, as text. |
| `ihex` | Intel HEX, as text. |
| `flex` | A FLEX binary, the format of FLEX's `.CMD` and `.BIN` files. |

One link can write several files, in different formats: a binary image
for an EPROM programmer, and S-records of the same code to load
through a monitor, say. Nothing is written if the link fails.

## Binary images

A binary image holds an area's bytes from its start address, with no
addresses of its own: the first byte of the file is the area's first
address. Gaps between segments, and uninitialized space within them,
hold the fill value (`fillval`).

The image ends after the last byte with contents, so an area's unused
end, or space reserved at its end, isn't written. With `fill = yes`,
the image is the area's whole size, padded with the fill value, which
is what an EPROM programmer usually wants:

```ld69-config
MEMORY {
    ROM: start = $E000, size = $2000, file = %O, fill = yes, fillval = $FF;
}
```

Areas that write to the same file follow one another in it, in the
order of `MEMORY`.

## S-records and Intel HEX

These formats give each byte's address, so they hold only the bytes
that have contents, at the addresses they are loaded at: no gaps, no
uninitialized space, no `fill = yes` padding, and nothing for `bss`
segments. A program loaded through a monitor then changes only the
memory it uses.

- **S-records** are `S1` records, of up to 16 bytes each, and an `S9`
  record at the end, which holds the entry point (0 without `-e`).
  There is no `S0` header record, which simple loaders may not expect.
- **Intel HEX** files are type 00 records, of up to 16 bytes each,
  and the end record, `:00000001FF`. With `-e`, a type 05 record before
  the end record holds the entry point.

Lines end with a carriage return and line feed on every computer, as
many monitors expect.

## FLEX binaries

A FLEX binary is the file FLEX loads with `GET`, or runs as a command
(`NAME.CMD`): records of bytes, each with its address, and a transfer
address that FLEX starts the program at. Like S-records, it holds only
the bytes that have contents, at their addresses.

Each record is `$02`, the address (high byte first), a count, and that
many bytes, up to 255; a new record starts where bytes resume after a
gap. With `-e`, the file ends with the transfer address: `$16` and the
address. Without it, FLEX loads the file but doesn't know where to
start it, which suits a file of data or one loaded by another program.

FLEX's own assembler writes shorter records, and pads the file with
zeros to the end of its last disk sector; FLEX reads either.

## The entry point

`-e SYM` (or `--entry SYM`) gives the address a loader should start
the program at: a symbol an import could name (an object's export, the
configuration's, `-D`'s), or an address. It goes into the `S9` record
of each S-record file, into a type 05 record in each Intel HEX file,
and is each FLEX binary's transfer address. A binary image has nowhere
to put it.

## An example

These two modules, linked with the configuration shown in
[The configuration file](ld69-config.md), make a ROM that starts the
board and prints a greeting through its ACIA:

```ca69
{{#include ../examples/ld69/main.s}}
```

```ca69
{{#include ../examples/ld69/acia.s}}
```

```
ca69 -g main.s                   # writes main.o
ca69 -g acia.s                   # writes acia.o
ld69 -C rom.cfg -o rom.s19 -m rom.map -Ln rom.lbl -e reset main.o acia.o
```

`rom.s19` is

```
{{#include ../examples/ld69/rom.s19}}
```

The code starts at `$E000`, then come the constant data (`RODATA`) and
the initial value of `DATA`, which `reset` copies to RAM. The reset
vector is the record at `$FFFE`, and the `S9` record holds the entry
point, `reset`. `BSS` and the direct page's `DPVARS` have no records,
since they are uninitialized. [Map, label and debug files](ld69-maps.md)
shows the map and label files from the same link.
