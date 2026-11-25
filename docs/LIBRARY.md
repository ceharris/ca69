# ca69 library format

Version 1.0. Written by `ar69`, read by `ar69`, `od69` and `ld69`.
This is the specification; in ca69's source, `src/common/libfile.c`
implements it, and `docs/PLAN.md` ("Libraries (milestone 8)") gives
the decisions behind it.

A library holds object files (its *members*), each whole, byte for byte
as `ca69` wrote it, with an index of each member's name and exports. The
linker uses the index to decide which members a program needs, and
decodes only those.

## Conventions

As in object files: little-endian `u8`, `u16` and `u32`; a *string* is a
`u32` index into the string table; a *count* is a `u32` giving the
number of entries that follow.

## Layout

```
header       magic, version, section count
directory    one entry per section
sections     in any order, at the offsets the directory gives
```

### Header (12 bytes)

| Offset | Type | Contents |
|---|---|---|
| 0 | 4 bytes | magic: `C` `L` `6` `9` (`43 4C 36 39`) |
| 4 | `u16` | major version: 1 |
| 6 | `u16` | minor version: 0 |
| 8 | `u32` | number of sections in the directory |

The magic differs from an object's (`CA69`) in one byte, so `ld69` and
`od69` tell the two apart by their first four bytes, whatever the file's
name. A reader rejects a file with another major version; a higher minor
version only adds sections, which a reader that doesn't know them skips.
The version is the library format's own: each member carries its own
object version.

### Directory

As in object files: one 12-byte entry per section (`u32` id, `u32` offset
from the start of the file, `u32` size), following the header. Sections
must lie within the file, an id may appear at most once, an absent
section is the same as one with no entries, and ids not listed here are
skipped.

| Id | Section |
|---|---|
| 1 | strings |
| 2 | members |
| 3 | contents |

Each section's entries must fill it exactly (except the contents, which
the members' entries locate).

### Strings (id 1)

As in object files: a count, then for each string its length (`u32`) and
its bytes, with no terminator and no NUL bytes, numbered from 0.

### Members (id 2)

A count, then for each member, in library order (the order `ld69`
searches them in, and `ar69 t` lists them in):

| Type | Contents |
|---|---|
| string | name: not empty, without `/` or `\`, unique in the library |
| `u32` | offset of its object file in the contents section |
| `u32` | size of its object file in bytes, at least 12 |
| count | exports, then each export's name as a string |

The exports are the names in the member's exports section (the object file format's
id 5), in the same order. Two members may export the same name (`ar69`
warns when it adds the second); `ld69` links the first in library order
that a program needs.

### Contents (id 3)

The members' object files. Each member's bytes lie within the section,
at the offset its entry gives; `ar69` writes them end to end in library
order, with nothing between them, but a reader doesn't rely on that.
Members may not overlap.

A reader checks the index (the rules above) when it reads the library,
and a member's object (the object file format) only when it decodes it: `ld69`
decodes the members it links, `od69` all of them.

## Example

A library of one member, `l1.o` (an object of 300 bytes that exports
`used`), as `ar69` writes it: the header (12 bytes), a directory of
three entries (36), the strings (24: the count, then the empty string,
`l1.o` and `used`, numbered 0 to 2; `ar69`'s string table, like
`ca69`'s, always starts with the empty string), the members (24: the
count, then `l1.o`'s name 1, offset 0, size 300, one export, and its
name 2) and the contents (300), 396 bytes in all.
