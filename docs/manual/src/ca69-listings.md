# Listings and debug information

## The listing

`ca69 -l file` (or `--listing file`) writes a listing beside the
object file: every line of the source, with the address it was
assembled at and the bytes it made. For this source, `listing.s`:

```ca69
{{#include ../examples/ca69/listing.s}}
```

`ca69 -l listing.lst listing.s` writes a listing whose first line names
ca69 and its version, followed by

```
{{#include ../examples/ca69/listing.lst}}
```

Each line has these columns:

- **The address**, 4 hex digits. An `r` after it means the address is
  relocatable: an offset in its segment, which the linker moves.
  Addresses in an `.org` region have no `r`.
- **The include depth**: 1 for the main file, 2 for a file it
  includes, and so on.
- **The bytes**, up to 4 on a line. A statement with more continues on
  the lines after it, with only an address and bytes, up to 12 bytes
  in all unless `--list-bytes` says otherwise. `rr` is a byte that the
  linker fills in, and `xx` an uninitialized byte.
- **The line**, as written in the source, starting in column 25 so
  that tabs in it line up as they do in the source.

Every line read is listed, including the lines of macro definitions
and the lines that a conditional skips. An `.include` line is followed
by the lines of the file it reads, and the header's "Current file"
names the file being read where pages start (see `--pagelength`
below).

### Macro expansions

By default, as above, a macro's call is listed with all the bytes its
expansion made, and the expansion's own lines aren't listed: a large
program's listing stays readable. With `--list-expansions`, the call
has no bytes, and the lines of the expansion follow it, each with its
own address and bytes, as written in the macro's body. A `+` after the
include depth marks each level of expansion:

```
{{#include ../examples/ca69/listing-expansions.lst}}
```

### Controlling the listing

| | |
|---|---|
| `.list off` / `.list on` | Stop and start listing lines. They nest: listing resumes after as many `on`s as there were `off`s. The `.list` lines themselves are listed. |
| `.listbytes n` | Show at most `n` bytes for a line, from 4 to 255, or `unlimited`; the same as `--list-bytes` from that point on. |
| `.pagelength n` | (Or `.pagelen`.) Split the listing into pages of `n` lines, from 32 to 127, or `unlimited`, as `--pagelength` does. Each page starts with a form feed and the header. |

The listing is written only when the source assembles without errors,
as the object file is. `--dump-code` (see
[Running ca69](ca69-usage.md#debugging)) prints the code without the
source, which is quicker to read when only the bytes matter.

## Debug information

`ca69 -g` (or `--debug-info`, or `.debuginfo +` in the source) adds to
the object file what a debugger or emulator needs to show the program
as its source:

- every symbol, labels and constants, not only the exported ones, with
  their scopes and sizes, and the lines that define and use them;
- each line of the source, with the bytes it made (its *spans*), and
  for lines in a macro's expansion, the depth of the expansion;
- the scopes (`.proc`, `.scope`, structures), with their sizes and
  spans;
- the source files, with their sizes.

The linker uses it for its [label file](ld69-maps.md#the-label-file) (`ld69 -Ln`), which then lists
every label, with its scopes (`print::putc`), and for the
[debug file](ld69-maps.md#the-debug-file) (`ld69 --dbgfile`), in the format of cc65's debug files, which
debuggers and emulators that read those can load. With `--dialect`,
the lines are those of the original source.

[`od69`](od69.md) prints the debug information of an object file.
