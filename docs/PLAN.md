# ca69 — 6809/6309 Cross-Assembler and Linker: Plan

## Goals

- A cross-assembler for the Motorola 6809 and Hitachi 6309 that accepts
  **ca65 syntax** (directives, expressions, macros, symbol scoping), with
  standard Motorola/Hitachi syntax for instruction operands.
- Assembler output is **relocatable object files**, linked by a separate
  **ld65-style linker** driven by a configuration file.
- Written in **C11**, built with **CMake**, tested with **ctest**.

## Tools

| Tool   | Role                                                        | When       |
|--------|-------------------------------------------------------------|------------|
| `ca69` | Assembler: source → object file (+ optional listing)        | Milestone 1–4 |
| `ld69` | Linker: object files + config → binary/S-record/Intel HEX, map, labels | Milestone 2–4 |
| `od69` | Object file dumper (debugging aid, like `od65`)             | Milestone 2 |
| `ar69` | Library archiver; linker pulls only needed members          | Later (design for it now) |

All tools share a common library (`src/common`).

## Design decisions

### Syntax

- Directives, expressions, macros, and symbol rules follow ca65.
- Instruction operands use Motorola/Hitachi syntax (`lda ,x+`, `ldd [$10,y]`,
  `pshs a,b,x`, 6309 `tfm`, bit-manipulation instructions, etc.).
- CPU selection: `.setcpu "6809"` / `.setcpu "6309"` and a `--cpu` command-line
  option. 6309-only instructions and registers are rejected in 6809 mode.

### Meaning of `<` and `>`

- **Default:** 6809 convention — `<expr` forces direct addressing,
  `>expr` forces extended addressing.
- A directive (ca65 `.feature`-style; exact spelling TBD) switches the
  prevailing meaning to the ca65 convention (low byte / high byte) or back.
  The setting applies from the directive onward, including through `.include`d
  files, and can also be set from the command line.
- `.lobyte()` / `.hibyte()` are always available regardless of mode.
- Macros are re-parsed at expansion, so the mode **in effect at expansion**
  applies.

### Direct page segments (analog of ca65 zeropage)

- A segment may be declared with the direct address size:
  `.segment "DPVARS": direct`.
- Symbols carry an address size (direct or absolute). Labels defined in a
  direct segment are direct; imported symbols are declared direct with
  `.globaldp`, `.importdp`, `.exportdp`. (6809 names only — no `zeropage`
  / `.globalzp` aliases.)
- The assembler selects the 2-byte direct encoding for direct symbols
  (including imported ones, since instruction size must be known at assembly
  time) and emits a fixup; the **linker** computes the operand byte.
- Same-named direct segments from different object files are concatenated by
  the linker, as with any segment.
- Placement rule: a direct segment may start anywhere but **must not cross a
  256-byte page boundary**. The operand byte is the low byte of the symbol's
  absolute address. (Config may add `align = $100` when page alignment is
  wanted.)
- Setting the DP register is the programmer's responsibility. Linker-defined
  symbols (e.g. `__DPVARS_RUN__` with `define = yes`) let code do
  `lda #.hibyte(__DPVARS_RUN__)` / `tfr a,dp`.

### `.setdp`

- `.setdp "SEGNAME"` declares which direct segment DP is assumed to address
  from that point on; `.setdp $20` declares an absolute page.
- With an absolute page, absolute symbols known to lie in that page are
  assembled with direct addressing automatically (lwasm-style).
- Direct references made under a `.setdp` are emitted as **linker
  assertions** (reusing the ca65 `.assert` mechanism); `ld69` verifies after
  placement that the referenced symbol lies in the assumed page.
- Without `.setdp`, no page-membership checking is done beyond the
  segment-fits-in-one-page rule.

### Object file format

- Versioned header followed by a table of sections; readers skip unknown
  sections, so new sections (e.g. full debug info) can be added later
  without breaking the format.
- Contents: string pool, source file table, segments (name, address size,
  alignment, fragments), imports and exports (with address sizes), fixup
  expression trees (with size and range-check kind, including a
  "direct-page offset" operation), linker assertions, and minimal line/scope
  tables.
- Designed so `ar69` libraries can index exports for selective linking.

### Linker (`ld69`)

- ld65-style config: `MEMORY`, `SEGMENTS`, `FILES`, `SYMBOLS`.
- Concatenates same-named segments, places them in memory areas, enforces
  alignment and the direct-page rule, resolves symbols, evaluates fixup
  expressions with range checks, and evaluates assertions.
- Output formats: **raw binary**, **Motorola S-records**, **Intel HEX**.
- Additional outputs: **map file**, **label/symbol file**.

### Listings and debug information

- `ca69` produces an **assembler listing** (source, addresses, bytes, macro
  expansions).
- ld65-style full debug info (`--dbgfile`) is **deferred**, but the
  architecture must allow it:
  - every token, expression, fragment, and symbol carries a source position
    (file, line, column);
  - symbols are tracked with scopes from the start, even before
    `.proc`/`.scope` are implemented;
  - the object format is extensible (see above).

## Architecture

### Common library (`src/common`)

- String pool, dynamic arrays, memory helpers.
- Diagnostics (errors/warnings with source positions).
- Expression tree representation and serialization.
- Object file reader/writer.
- 6809/6309 opcode tables, tagged by CPU.

### Assembler (`src/ca69`)

1. **Scanner** — ca65-style tokens with source positions.
2. **Macro/conditional layer** — macro bodies stored as token streams and
   replayed; `.if` family.
3. **Parser** — directives and instructions; `<`/`>` interpretation depends
   on the current mode.
4. **Symbol table** — scopes, cheap locals (`@label`), unnamed labels
   (`:` / `:+` / `:-`), address size per symbol.
5. **Expression evaluator** — folds constants; keeps unresolved expressions
   as trees for the object file.
6. **Instruction encoder** — all 6809 and 6309 addressing modes, including
   indexed (5/8/16-bit offsets, accumulator offsets, auto-inc/dec, indirect,
   PC-relative) and 6309 extensions.
7. **Segments and fragments** — literal bytes, fixups, fills.
8. **Output** — object file writer, listing writer.

### Linker (`src/ld69`)

1. Config file parser.
2. Object (and later library) loader.
3. Segment collection and placement.
4. Symbol resolution.
5. Fixup and assertion evaluation.
6. Output writers (binary, S-record, Intel HEX), map file, label file.

## Testing

- Unit tests in C, run through ctest.
- **Golden instruction-encoding tests:** a manually run developer tool
  (`tools/golden.py`, Python 3, standard library only; also available as the
  `golden-check` / `golden-update` CMake targets when configured with
  `-DCA69_LWASM_CHECK=ON`, off by default) assembles instruction lists with
  lwasm (lwtools 4.23) and writes expected bytes to committed golden files.
  The file format is documented in `tests/golden/README.md` and is also read
  by the C test support code (`tests/support/golden.c`).
  Regular test runs compare only against the committed files — **no build- or
  test-time dependency on lwtools**.
- End-to-end tests: assemble + link small programs and compare output images,
  map files, and expected diagnostics.

### Validating the golden files

lwasm is mature and widely used, but it is not assumed to be bug-free. There is
**no separate up-front validation of lwasm**; what must be trustworthy is the
committed golden data, and that is validated during milestone 1:

1. **Differential testing.** ca69's opcode tables are built independently from
   the Motorola and Hitachi datasheets. Agreement between ca69 and lwasm is
   taken as strong evidence of correctness. Every disagreement is resolved
   against the datasheets, and the correct bytes are recorded in the golden
   file with a comment explaining the discrepancy.
2. **Manual review of high-risk areas**, where both implementations are most
   likely to be wrong:
   - indexed postbyte edge cases: zero offsets, the 5/8/16-bit offset
     boundaries, PC-relative offsets (relative to the end of the
     instruction), and which indirect forms are legal (e.g. `[,X+]` is
     illegal, `[,--X]` is legal);
   - 6309 extensions: W-register indexed modes, `TFM`, bit-manipulation
     instructions (`BAND`, `LDBT`, …), 32-bit `LDQ` immediate, and the
     additional `TFR`/`EXG` register codes. Much of the 6309 native-mode
     instruction set was never officially documented by Hitachi and the
     community references come from reverse engineering, so trust is lowest
     here.
3. **No optimizer choices in golden data.** Golden test lines force operand
   sizes explicitly so the files record correct encodings, not lwasm's
   choice of shortest encoding.
4. **Optional third check.** Golden bytes may be run through an independent
   disassembler (e.g. MAME's `unidasm`, which supports the 6809 and 6309) to
   catch errors that ca69 and lwasm happen to share.

Running test programs on hardware or an emulator is not needed to validate
encodings; it becomes relevant in milestone 4, when linked images are checked
to load and run.

## Milestones

| # | Milestone | Done when |
|---|-----------|-----------|
| 0 | Skeleton: CMake project, common library, diagnostics, test harness, golden-file generator | `ctest` runs a trivial test (**done**) |
| 1 | Scanner, expressions, full 6809/6309 instruction encoder | Golden tests pass for every opcode and addressing mode; all ca69/lwasm disagreements resolved against the datasheets; high-risk areas reviewed by hand |
| 2 | Object format, `od69`, minimal `ld69` (config parsing, raw binary output) | Two modules assemble, link, and produce a correct image |
| 3 | Core ca65 features: segments, `.import`/`.export`, data directives, `.if`, simple macros, cheap locals, unnamed labels, `<`/`>` mode directive, direct segments, `.setdp` | Real programs build |
| 4 | Listing, S-record and Intel HEX output, map file, label file | Output loads on hardware or in an emulator |
| 5 | Later: `ar69` and library search; `.proc`/`.scope`, `.struct`/`.union`, `.enum`, `.repeat`, `.define`, string functions; debug info | — |

## Open questions

- **Instruction sizing for forward references.** ca65 assumes the larger form
  for symbols it hasn't seen yet (extended addressing, 16-bit indexed
  offsets); lwasm makes multiple passes and picks the smallest encoding.
  Decide before the end of milestone 1.
- Exact spelling of the `<`/`>` mode directive and of prefixes that force
  direct or extended addressing in either mode.
- Which label-file formats to support (MAME, XRoar, generic).
