# Tests compared with as9

Each `NAME.asm` here is a source for as9, the Motorola freeware 6809
assembler, and `NAME.s19` the S-records as9 makes from it. ctest's
`as9_NAME` (`tests/CMakeLists.txt`) translates the source with `tr69
--dialect as9`, which writes the linker configuration too, assembles the
translation with ca69, links it with ld69 to S-records, and compares the
two S-record files as memory with `image_compare` (`tests/support/`):
the same bytes at the same addresses, however the records are split.
`as9_dialect_NAME` does the same with the translation made as ca69
reads the source (`ca69 --dialect as9 --ld-config ...`).

The expected S-records are written by `tools/as9ref.py` and committed;
regular test runs never need as9 (see "Reference material" in
`CLAUDE.md` for where it is and how to build it).

```
tools/as9ref.py update tests/as9      # write NAME.s19 for every NAME.asm
tools/as9ref.py check tests/as9       # compare every NAME.s19 with as9
```

Configured with `-DCA69_AS9_CHECK=ON`, the build also has
`as9ref-update` and `as9ref-check` targets that run these.

## Writing tests

- **No errors.** `tools/as9ref.py` fails on a source as9 reports errors
  in: an image made with errors is no reference. Its warnings (such as
  "Value truncated" for an `FCB` value above $FF) are allowed, since some
  tests are about what as9 does then; `--verbose` shows them.
- **No `OPT l` with `OPT nol`.** as9 run without a listing (as the
  tool runs it) crashes on a source that turns its listing on and off
  again. Unit tests (`tests/unit/test_tr69.c`) cover their translation.
- **Forward references matter.** as9 gives an operand using a symbol
  defined later the largest form, which tr69 asks of ca69 with `>`;
  `forward.asm` tests it, with references to small values that would
  otherwise be sized smaller.
- One source per test. as9 can assemble several files as one, but these
  tests don't need to.
