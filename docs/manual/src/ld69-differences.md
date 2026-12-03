# Differences from ld65

ld69 follows ld65 2.19, the linker of the cc65 suite, except where
this chapter says otherwise. Most of the differences come from the
6809 and its 16-bit addresses; the rest are choices made where
ld65's behavior was judged a trap.

## Files

- Object files and libraries are ca69's own: ld69 can't read ld65's,
  nor ld65 ld69's.
- The output formats are `bin`, `srec` (S-records), `ihex` (Intel
  HEX) and `flex` (FLEX binaries). ld65 has `bin`, `o65` and `atari`,
  and none of the others. There is no `FORMATS` section.
- `-e` (`--entry`) gives an entry point for S-records, Intel HEX and
  FLEX binaries; ld65 has none.
- `-Ln` writes ld69's generic label file (`NAME=0xVALUE`), with
  scoped labels by their full names; `--label-format vice` gives
  ld65's format, VICE's. ld69's file lists an exported label once,
  where ld65's lists it twice.
- The debug file gives address sizes as `direct` and `absolute`, and
  every file's modification time as 0. It has no C symbols (`csym`,
  from ca65's `.dbg`) and no `type` records.
- The map's addresses and sizes have 4 hex digits rather than 6, and
  a direct export's flag is `D` rather than ld65's `Z`.

## Memory and placement

- Memory areas must fit in 64K: start at most `$FFFF`, and end by
  `$FFFF`.
- The direct page takes the place of the 6502's zero page. A segment
  is direct when its objects say so (`.segment "NAME": direct`), not
  by its type in the configuration, so there is no `type = zp`; and a
  direct segment that crosses a page boundary is an error. Address
  sizes in `SYMBOLS` and `-u` are `direct` and `absolute`, not `zp`,
  `far` or `long`.
- A segment of `type = bss` with bytes that have contents is an
  error; ld65 warns and leaves them out.
- A binary image ends at the area's last byte with contents (unless
  `fill = yes`), so uninitialized space at its end isn't written. ld65
  writes it, as fill.
- A segment that runs in an area but is stored in another keeps its
  space in the run area's image, so the bytes after it stay at their
  addresses. ld65 leaves it out of that area's file.
- Pieces of a segment are aligned at the addresses they run at.
- `align` may be given with `start` or `offset` (the address must be a
  multiple of it); `align_load` must be a power of two.

## The configuration

- Any value may name symbols whose values don't depend on placement
  (`-D`'s, `SYMBOLS`'s, objects' exported constants). ld65 allows
  names only in a memory area's `start` and `size`.
- Sections may come in any order: a segment may name a memory area
  defined further on, and `FILES` may come before `MEMORY`.
- Not supported: the `bank` attribute, the `CONDES` feature, segments
  of `type = overwrite`, and the `FORMATS` section.

## Linking

- Every export's value is worked out on every link, so an error in
  one is reported whether or not a map or label file is asked for.
  ld65 works out unused exports only for those files.
- Every failed assertion is reported; ld65 stops at the first error.
- Errors are reported at their line and column in the source or the
  configuration, where ld65 gives the line.
- `-L` takes its directory in the next word only: `-L dir`, not
  `-Ldir`.
- `-D` takes a name alone, `-Dsym` or `-D sym`, as the value 0, as
  ca69's `-D` does; ld65 rejects it.
- Options not in ld69: `-(` and `-)` (`--start-group`,
  `--end-group`: library groups), `-t` (`--target`), `-v`,
  `--allow-multiple-definition`, `--cfg-path`, `--large-alignment`
  and `--module-id`.
