# Tests compared with a09

Each `NAME.asm` here is a source for a09, the 6809 assembler of L. C.
Benschop and Hermann Seib, and `NAME.s19` the S-records a09 1.68 makes
from it. ctest's `a09_NAME` (`tests/CMakeLists.txt`) translates the
source with `tr69 --dialect a09`, which writes the linker configuration
too, assembles the translation with ca69, links it with ld69 to
S-records, and compares the two S-record files as memory with
`image_compare` (`tests/support/`), as the tests compared with as9 do.
`a09_dialect_NAME` does the same with the translation made as ca69 reads
the source (`ca69 --dialect a09 -D ... --ld-config ...`), run directly
by `a09_dialect_NAME_assemble`, since cmake would take `-D` as its own
option.

The expected S-records are written by `tools/a09ref.py` and committed;
regular test runs never need a09 (see "Reference material" in
`CLAUDE.md` for where it is).

```
tools/a09ref.py update tests/a09      # write NAME.s19 for every NAME.asm
tools/a09ref.py check tests/a09       # compare every NAME.s19 with a09
```

Configured with `-DCA69_A09_CHECK=ON`, the build also has
`a09ref-update` and `a09ref-check` targets that run these.

## Writing tests

- **No errors.** `tools/a09ref.py` fails on a source a09 reports errors
  in: an image made with errors is no reference.
- **Versions.** Lines `; -D NAME=VALUE` before the first statement give
  the values that a09's `-D` would: ctest passes them to `tr69` as
  `--define NAME=VALUE`, and to `ca69` as `-D NAME=VALUE`. Stock a09's own `-D` defines nothing a source
  can use, so `tools/a09ref.py` gives a09 the same values as `EQU`s, in
  a file it reads before the source.
- **`SETDP` first, if at all.** a09 doesn't reset its direct page
  between its passes, so a direct operand before a later `SETDP` is
  sized differently in its second pass, which a09 reports as a label
  defined twice. `setdp.asm` starts with its `SETDP`.
- **No forward `,PCR`.** a09 sizes a `,PCR` offset to a name defined
  later differently in its two passes, with the same error.
- One source per test. Reading several files as one, and `END` ending
  only its file, are tested with `tr69` itself
  (`tests/data/tr69/a09-first.asm`), since a09 stops at the first
  `END`.
