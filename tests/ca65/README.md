# Tests compared with ca65

Each `NAME.s` here is a test that ca69 and ld69 must build to the same
image as ca65 and ld65 (cc65 2.19), `NAME.bin`. ca65 assembles only 6502
code, so the sources use only what doesn't depend on the CPU: data
directives, symbols, expressions, segments, conditionals, macros and
included files (and, as milestones 5 and 6 add them, scopes, structures,
`.repeat`, `.define`, string functions and so on). Symbol values are
checked by putting them in the image (`.dbyt sym`).

The expected images are written by `tools/ca65ref.py` and committed;
regular test runs never need cc65. ctest runs one test per source,
`ca65_NAME` (`tests/CMakeLists.txt`).

```
tools/ca65ref.py update tests/ca65      # write NAME.bin for every NAME.s
tools/ca65ref.py check tests/ca65       # compare every NAME.bin with ca65
```

Configured with `-DCA69_CA65_CHECK=ON`, the build also has
`ca65ref-update` and `ca65ref-check` targets that run these.

## Files

- `NAME.s`: a test. Every `.s` file here is one, so files it includes
  have other extensions (`.inc`, and `.dat` for `.incbin`).
- `NAME.bin`: its expected image, from ca65 and ld65.
- `NAME.cfg`: its linker configuration, if it needs its own; otherwise
  `ca65.cfg`. Both linkers read the same file, so it uses only what ld69
  accepts.

## Writing tests

- **Words are big-endian in ca69 and little-endian in ca65.** ca69's
  `.word`, `.addr` and `.dword` are big-endian, as the 6809 reads them,
  and ca65's little-endian, as the 6502 does, so the tests don't use
  them. Write 16-bit values with `.dbyt` (big-endian in both) and
  32-bit ones as two, `.dbyt .hiword(v), .loword(v)`.
- **No `<`, `>` or `^` as byte operators.** In ca69 `<` and `>` force
  operand sizes (unless `.feature lt_gt_bytes`, which ca65 doesn't have);
  write `.lobyte()`, `.hibyte()` and `.bankbyte()`.
- **Values must be in range for ca65.** ca65's `.byte` takes 0 to 255 and
  its `.dbyt` 0 to 65535; ca69 also takes negative values down to -128
  and -32768. Mask negative values (`-1 & $ff`).
- **Nothing printed.** `tools/ca65ref.py` fails if ca65 or ld65 prints
  anything, a warning or the text of an `.out`, so the expected images
  come from clean builds. (ld65 warns, for example, when a segment is
  aligned more than its configuration says; `ca65.cfg` aligns `CODE` to
  8 for `data.s`.)
- One source per test. A test of several modules (imports and exports
  between them) needs more than this directory's tests do now.
