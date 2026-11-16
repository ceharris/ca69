# Golden instruction-encoding files

Each `.gold` file lists single instructions and the bytes they must assemble
to. The expectations are generated with lwasm (lwtools 4.23) by
`tools/golden.py` and committed; regular test runs never need lwasm.

The format is read by `tools/golden.py` and by `tests/support/golden.c`.
Keep the two in sync when changing it.

## Format

Lines are processed top to bottom. Leading and trailing whitespace is ignored.

| Line | Meaning |
|------|---------|
| *(blank)* or `# ...` | Comment |
| `@cpu 6809` / `@cpu 6309` | CPU for the following lines (default `6809`) |
| `@org ADDR` | Address each following instruction is assembled at (default `$1000`) |
| `@setdp PAGE` / `@setdp none` | Assumed direct page for the following lines (default `none`) |
| `@equ NAME VALUE` | Define a symbol for all following lines |
| `INSN` | Test line with no expectation yet; `golden.py update` fills it in |
| `INSN => BYTES` | Expected encoding, in agreement with lwasm |
| `INSN => error` | The instruction must be rejected |
| `INSN =! BYTES # reason` | **Override**: expected encoding set by hand from the datasheets because lwasm disagrees. The `# reason` comment is required. |

- `ADDR`, `PAGE` and `VALUE` are `$hex` or decimal numbers.
- `BYTES` is a list of two-digit hex bytes separated by spaces, e.g. `a6 88 10`.
- The marker (`=>` or `=!`) must have whitespace on both sides.
- Text after `#` on the expectation side is a comment and is preserved by
  `golden.py update`.
- `INSN` is written without a label and without leading whitespace. Each
  test line is assembled on its own, after the `@equ` definitions in effect.

## Writing test lines

- **Force operand sizes explicitly** (`<` / `>` for direct / extended;
  `<<` / `<` / `>` for 5 / 8 / 16-bit offsets) wherever the assembler would
  otherwise choose a size. The golden data must record correct encodings,
  not lwasm's choice of the shortest one. These operators mean the same in
  lwasm and ca69 (see `docs/PLAN.md`), so test lines need no translation.
- **Zero offsets:** write `,x` for the no-offset form, or `<<0,x` for a
  5-bit zero offset. An unforced `0,x` gives `,x` in ca69 but a 5-bit
  offset in lwasm, and an unforced `[0,x]` gives `[,x]` in ca69 but an
  8-bit offset in lwasm.
- **PC-relative:** `n,PCR` takes a target address and `n,PC` takes the
  offset itself, in both assemblers. Force the size of both.
- **6309:** separate the immediate value and the address of `aim`, `oim`,
  `eim` and `tim` with a comma (`aim #$3f,4,u`). The programming reference
  uses `;`, which lwasm accepts but which starts a comment in ca69. Write
  the zero register as `0` (lwasm rejects `00`).
- ca69's size prefixes (`dp:`, `ext:`, `b5:`, `b8:`, `b16:`) don't exist in
  lwasm, so they are tested by ca69-only tests, not golden files.
- With no `@setdp`, lwasm assumes direct page 0, so an unforced `lda $10`
  assembles as direct. Avoid relying on that; force the mode instead.
- lwasm ends an operand at the first space (the rest is a comment), so
  write expressions without spaces: `lda #*&$ff`, not `lda #* & $ff`.
- Avoid lines where lwasm is more lenient than ca69 by design; test those
  with ca69's unit tests instead. lwasm ignores an operand on an inherent
  instruction (`nop 1`), doesn't range-check 16-bit values (`ldd #$10000`),
  and keeps the low byte when forcing direct to an address outside the
  `setdp` page; ca69 reports all three as errors.

## How ca69 is tested against them

`test_encoding` assembles each test line with ca69 (after the `@equ`
definitions, as `NAME = VALUE` lines) and compares the bytes. An `@setdp`
page behaves like ca69's `.setdp`; with none, ca69 assumes page 0 as
lwasm does. Only the files listed in `CA69_ENCODING_FILES` in
`tests/CMakeLists.txt` are compared, since a file is added there once ca69
supports everything in it; `test_golden` checks that every file parses and
has an expectation on every line.

## Tools

```
tools/golden.py update tests/golden     # fill in missing / refresh "=>" lines
tools/golden.py check tests/golden      # compare all expectations with lwasm
```

`update` never changes `=!` lines. `check` reports any `=>` line where lwasm
disagrees, any line without an expectation, and any `=!` line that lwasm now
agrees with (it can be turned back into `=>`).

With `-DCA69_LWASM_CHECK=ON`, CMake also provides `golden-check` and
`golden-update` targets that run the same commands.
