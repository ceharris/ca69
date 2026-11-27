# Tests compared with ASMB

Each `NAME.asm` here is a source for ASMB, TSC's 6809 assembler under
FLEX, and `NAME.cmd` the FLEX binary ASMB makes from it: ASMB itself,
`ASEMB.CMD` on flexemu's system disk, run in flexemu (see "Reference
material" in `CLAUDE.md`). Once the `asmb` dialect exists (milestone
12, task 2), ctest translates each source with `tr69 --dialect asmb`,
assembles the translation with ca69, links it with ld69 to a FLEX
binary (`format = flex`), and compares the two binaries as memory and
transfer address with `image_compare` (`tests/support/`); until then
nothing runs them.

The binaries are written by `tools/asmbref.py` and committed; regular
test runs never need flexemu. Each is kept as ASMB wrote it, with the
zeros that fill its last sector on the FLEX disk.

```
tools/asmbref.py update tests/asmb      # write NAME.cmd for every NAME.asm
tools/asmbref.py check tests/asmb       # compare every NAME.cmd with ASMB's
tools/asmbref.py list tests/asmb/x.asm  # print ASMB's listing of a source
```

Configured with `-DCA69_ASMB_CHECK=ON`, the build also has
`asmbref-update` and `asmbref-check` targets that run the first two,
on these sources and on `tests/link/flex.asm`.

## Writing tests

- **No errors.** `tools/asmbref.py` fails on a source ASMB reports
  errors in: a binary made with errors is no reference. Warnings (a
  value cut down, say) are allowed.
- **FLEX file names.** A source's name, without `.asm`, is a FLEX file
  name: a letter, then up to 7 letters, digits, `-` or `_`.
