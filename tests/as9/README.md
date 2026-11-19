# Tests compared with as9

Each `NAME.asm` here is a source for as9, the Motorola freeware 6809
assembler, and `NAME.s19` the S-records as9 makes from it. ctest's
`as9_NAME` (`tests/CMakeLists.txt`) translates the source with `tr69
--dialect as9`, which writes the linker configuration too, assembles the
translation with ca69, links it with ld69 to S-records, and compares the
two S-record files as memory with `srec_compare` (`tests/support/`):
the same bytes at the same addresses, however the records are split.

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
- **Backward references only, for now.** as9 gives a forward reference
  the largest form; tr69 doesn't yet make ca69 do the same (milestone 7,
  task 2), so a forward reference to an address below $100, or a close
  one with `,PCR`, would be sized differently.
- One source per test. as9 can assemble several files as one, but these
  tests don't need to.
