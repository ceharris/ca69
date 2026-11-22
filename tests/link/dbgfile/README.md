# The debug file (`ld69 --dbgfile`)

`ld69_dbgfile` (in `tests/CMakeLists.txt`) assembles these modules and
links them, and compares the debug file with `dbgfile.dbg`:

- `main.s`, assembled with `-g`: a macro, a `.repeat`, a `.proc` with
  a cheap local, an anonymous `.scope`, a `.struct`, an `.enum`, a
  variable (`.set`), an included file (`inc.s`), an `.incbin`
  (`blob.bin`), and constants whose values name imports: from another
  module (`viaimp`, in `putc.o`'s segment), from the configuration
  (`dataload`, no segment), and an import nothing else uses (`noval`,
  no value: `-g` adds no import).
- `ext.s`, assembled with `-g`, linked from a library (`dbgfile.lib`):
  its `ext` is the symbol `main.o`'s import names (`exp=`).
- `putc.s`, assembled without `-g`: its module has a file (size 0) and
  no lines, scopes or symbols.

`dbgfile.cfg` puts `DATA` in ROM but runs it in RAM (the segment's
`start` is its run address, `ooffs` its load offset), `BSS` in RAM with
no file (no `oname`), and `ROM` and `VEC` in one S-record file (`ooffs`
counts the image: `VECTORS` follows `ROM`'s 29 bytes).

## Checked against ld65

`dbgfile.dbg` was checked against ld65 2.19's debug file for the same
link (2026-11-22): `main.s` with `inx` for `incb` (both one byte), the
other sources as they are, assembled with `ca65 -g` (`putc.s` without),
`ar65 r dbgfile.lib ext.o`, and `ld65 -C dbgfile.cfg -D unused=7
--dbgfile dbgfile.dbg main.o putc.o dbgfile.lib` with `format = bin`
(ld65 has no S-records). With each record's ids replaced by what they
name, the two files have the same lines and their spans, scopes, sizes,
symbols, values, segments and the lines that define and refer to each
symbol, but for these differences:

- **Ids.** ld65 numbers lines, spans and symbols in ca65's order (from
  its hash tables); ld69 in the object's (lines and symbols as the
  source has them, spans by segment, start and size).
- **Lines ca65 keeps and ca69 doesn't** (docs/PLAN.md, "Debug
  information in objects as built"): the `.endstruct`, `.endproc` and
  `.endscope` lines, which define ca65's hidden symbols for a scope's
  size; and every line of a module assembled without `-g`
  (`putc.s`'s three), whose file's size is then 0 here (ld65: 55).
- **Segments.** ld65 also lists ca65's empty `RODATA`, `ZEROPAGE` and
  `NULL`, which ca65 puts in every object.
- **Address sizes**: `direct` for ld65's `zeropage`; `minus` (-2) is
  `long` in ca65, `absolute` in ca69, which has no larger size.
- **`noval`**: ld65 needed `-D unused=7` to link, as ca65 writes the
  import `noval`'s value names, and so has `val=0x7` and an `unused`
  import symbol; ld69 has neither.
- **`type` records** (cc65's types of data spans, `type=` on a span):
  none here.
- **Modification times** are 0 (`mtime=0x00000000`), and `main.s` is a
  byte longer (`incb`).

cc65's own reader of debug files (`src/dbginfo/` in cc65, with its
`dbgsh`) loads `dbgfile.dbg` and the Mk2 ROM's debug file, and resolves
their lines, spans, scopes and symbols.
