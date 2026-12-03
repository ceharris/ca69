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
| `ar69` | Library archiver; linker pulls only needed members          | Milestone 8 |

All tools share a common library (`src/common`).

## Design decisions

### Syntax

- Directives, expressions, macros, and symbol rules follow ca65.
- Instruction operands use Motorola/Hitachi syntax (`lda ,x+`, `ldd [$10,y]`,
  `pshs a,b,x`, 6309 `tfm`, bit-manipulation instructions, etc.).
- CPU selection: `.setcpu "6809"` / `.setcpu "6309"` (from where it
  appears) and a `--cpu` command-line option. 6309-only instructions and
  registers are rejected in 6809 mode.
- As in ca65, only the selected CPU's mnemonics and register names are
  reserved. On a 6809, the 6309's mnemonics can be symbol names (`addr`),
  and so can E, F and W before a comma in an indexed operand (`e,x` is a
  symbol offset). Where only a register can appear (`tfr w,d`, `,w`), a
  6309 register on a 6809 is reported as one.

### Meaning of `<` and `>`, and forcing operand sizes

**Default (6809) mode** follows lwasm exactly, so golden test lines are the
same text for both assemblers:

| Syntax | Forces |
|---|---|
| `<addr` / `>addr` | direct / extended addressing |
| `<<n,R` / `<n,R` / `>n,R` | 5-bit / 8-bit / 16-bit indexed offset |
| `<n,PCR` / `>n,PCR` | 8-bit / 16-bit PC-relative offset |
| `[<n,R]` / `[>n,R]` | 8-bit / 16-bit offset, indirect |

- These operators force sizes only at the start of an operand or just
  inside `[`. Elsewhere, including after `#`, unary `<` and `>` are errors;
  use `.lobyte()` / `.hibyte()`. (`<<` at the start of an operand can't be
  ca65's shift-left operator, since nothing precedes it.)
- Impossible combinations are errors: there is no 5-bit indirect or 5-bit
  PC-relative offset, and no direct-mode indirect (`[<addr]`).

**Byte mode:** `.feature lt_gt_bytes` (or `.feature lt_gt_bytes +`) switches
unary `<` and `>` to ca65's low-byte / high-byte meaning;
`.feature lt_gt_bytes -` switches back. The command-line equivalent is
`--feature lt_gt_bytes`.

- The setting applies from the directive onward, including through
  `.include`d files.
- Macros are re-parsed at expansion, so the mode **in effect at expansion**
  applies.
- `.lobyte()` / `.hibyte()` work in both modes.

**Size prefixes** work in both modes, in the same positions as the
operators, and are the only way to force sizes in byte mode:

| Prefix | Equivalent | Applies to |
|---|---|---|
| `dp:` / `ext:` | `<` / `>` | memory operands (direct / extended) |
| `b5:` / `b8:` / `b16:` | `<<` / `<` / `>` | indexed and PC-relative offsets |

- Examples: `lda dp:$10`, `lda ext:$10`, `lda b5:1,x`, `leax b8:tbl,pcr`,
  `lda [b16:$10,x]`.
- A memory prefix on an indexed operand, or an offset prefix on a memory
  operand, is an error. Prefixes are case-insensitive, like mnemonics and
  register names. `dp::name` is a scoped symbol, not a prefix.

**Related sizing rules:**

- A zero offset uses the no-offset form (`0,x` and `field,x` with
  `field = 0` assemble as `,x`: same size and one cycle faster) unless a
  size is forced (`<<0,x` / `b5:0,x` gives the 5-bit form). lwasm keeps
  `0,x` as a 5-bit offset, so golden lines force the size where this matters.
- Forcing direct addressing keeps the low byte of the address, as lwasm
  does, while DP = 0 is only the default assumption. Under an explicit
  `.setdp`, forcing direct on a constant address outside that page is an
  error.
- An unforced indexed offset whose value is known uses the smallest form:
  none for 0 (from X, Y, U or S), then 5, 8 or 16 bits. There is no 5-bit
  indirect offset, so small indirect offsets use 8 bits, as the datasheet
  says.

### Indexed operands

- `n,PCR` takes a target address; the offset stored is from the end of
  the instruction, wrapping around the 64K address space. `n,PC` takes the
  offset itself. Both follow lwasm.
- `A,R`, `B,R` and `D,R` are accumulator offsets: an accumulator name
  followed by a comma is always the register, never a symbol.
- Offset ranges: 5-bit -16 to 15, 8-bit -128 to 127, and 16-bit -32768 to
  65535 (like a 16-bit address, so `$C000,x` works).
- Errors, from the datasheet's table of legal forms: 5-bit indirect and
  5-bit PC-relative offsets, `[,R+]` and `[,-R]`, auto-increment or
  decrement with an offset or with PC, accumulator offsets from PC, a
  PC-relative operand without an offset, and `[<addr]` (there is no
  direct-page indirect mode; `[addr]` and `[>addr]` are extended indirect).

### Branches and register operands

- A branch's offset is from the end of the instruction. Long branches
  reach any address by wrapping around 64K. Size operators and prefixes
  on a branch target are errors, since `bra` and `lbra` are separate
  instructions.
- Push/pull lists take CC, A, B, D, DP, X, Y, U or S, and PC in any order,
  or an immediate postbyte (`pshs #$16`), as lwasm does. A stack's own
  pointer (`pshs s`) is an error. A register listed twice, or A or B with
  D, is a warning: harmless, but probably a mistake.
- `tfr`/`exg` accept registers of different sizes. The programming
  reference documents the result on the 6809 and the 6309 (they differ),
  and lwasm accepts them too.

### 6309 operands

- `aim`, `oim`, `eim` and `tim` separate the immediate value from the
  address with a comma: `aim #$3f,4,u`. The programming reference uses
  `;`, which starts a comment in ca65 syntax (lwasm accepts both).
- Bit operations are written `band r,sBit,dBit,addr`, as in the
  programming reference. Bit numbers must be constants from 0 to 7, known
  when the line is read. The address is always direct; an unforced
  address must be in the assumed direct page (it is an error otherwise,
  as in lwasm), while `<addr` keeps the low byte like any forced direct
  operand.
- Offsets from W are always 16 bits (the only form the CPU has); a zero
  offset uses `,W`, and `<`/`<<` on a W offset are errors.
- The zero register is written `0` in register pairs (`tfr 0,a`); it is
  encoded as $C (the CPU also treats $D as zero).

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

Details decided in review of #19:

- Segment attributes are `: direct` and `: absolute` (ca65 also accepts
  `direct` for zeropage). A later `.segment` for the same name may omit
  the attribute; giving a different one is an error.
- A label has its segment's address size. Besides `.importdp`,
  `.exportdp` and `.globaldp`, `name: direct` in an `.import`, `.export`
  or `.global` list declares a symbol direct (ca65's form). A `=`
  constant whose value is a direct symbol plus or minus a constant
  (`count = vars + 2`) is direct; a constant value is direct or
  absolute by its value. `.exportdp` of a label in an absolute segment
  is an error.
- `.global name` is an export if the file defines `name`, an import
  otherwise (decided at the end of the file, as in ca65).
  `.export name = expr` defines and exports in one statement, and so do
  `.exportdp` and `.global`.
- In `ld69`, a segment is direct when its objects say so; objects that
  disagree about one segment are an error naming both object files. The
  config has no segment type for direct (ld65's `type = zp` also means
  uninitialized): direct is about addressing, initialized or not is
  `type`, and a direct segment may be `rw` or `bss`.
- A direct segment that crosses a page is an error at placement.
- An import declared direct that an absolute export resolves is a
  warning at the import, as in ld65: it is correct only if the export's
  page is the one DP holds, which `.setdp` assertions check. Importing a
  direct export as absolute is fine.

In `ld69` (milestone 3, task 9; checked with ld65 2.19; `link.c`):

- A segment's address size is its first object's; each object that
  disagrees is an error naming it and that first object ("b.o: segment
  'DPVARS' is absolute, but it's direct in a.o"). ld65 says only "Module
  'b.o': Type mismatch for segment 'ZP'".
- The page rule: a direct segment's first and last bytes, alignment
  gaps between its pieces included, are in the same page; otherwise an
  error at the segment in the config, giving its addresses. ld65 has no
  such check for zeropage segments (a range error at a fixup is the
  first sign); on the 6809 a direct segment may be in any page, so the
  check is ld69's own.
- The direct import warning is at the import, with a note at the
  definition ("'x' is imported as direct, but b.o defines it as
  absolute"); ld65 says "Address size mismatch for 'x': Exported from
  b.o, b.s:1 as 'absolute', import in a.o, a.s:1 as 'zeropage'". The
  link still succeeds.
- The config's symbols (`__NAME_LOAD__`, `__NAME_RUN__`,
  `__NAME_SIZE__`) are absolute, even for a direct segment, as in ld65:
  the segment's address can be in any page, and they are mostly used
  as immediate values (`lda #>__DP_LOAD__`, `tfr a,dp`), where address
  size doesn't matter. A direct import of one gets the warning (decided
  by the user, task 9).

In `ca69` (milestone 3, task 8; checked with ca65 2.19; `symtab.c`,
`directive.c`, `asm.c`):

- A value's address size: a constant is direct from 0 to 255; a
  link-time base plus or minus a constant has the base's (a direct
  import, or a direct segment's start, so labels in direct segments are
  direct); anything else has none. ca65 also calls `v*2` zeropage when
  `v` is; ca69 doesn't. Labels in an `.org` region are constants, so a
  direct segment's `.org` labels are direct only below $100.
- A memory operand known only at link time gets direct addressing when
  its value is direct, and extended otherwise. Forward references
  included: relaxation starts at the direct form, so `lda v` before a
  direct segment defines `v` is direct (ca65 uses absolute there, with a
  warning).
- `.import` declares absolute; `.importdp`, direct. `.export` and
  `.global` declare nothing; `.exportdp` and `.globaldp`, direct. A
  `name: direct` or `name: absolute` in any of these lists overrides the
  directive's default, as in ca65 (`.importdp m: absolute` is absolute).
  The size names are case-insensitive, with `dp` and `abs` as short
  forms (review of #27); ca65's `zp`, `zeropage` and so on aren't
  accepted. Declaring a symbol both sizes is an error naming
  both declarations.
- An export's address size is the declared one, or else its value's
  (absolute if none). Exporting as direct a symbol whose value is
  absolute (a label in an absolute segment, a constant outside 0-255, an
  absolute import plus a constant) is an error after layout; ca65 only
  warns. A value with no address size (`.lobyte(f)`) can't be checked
  and is exported as declared.
- `CODE` is absolute: `.segment "CODE": direct` is an error, as in
  ca65. A segment's first `.segment` without an attribute makes it
  absolute, so a later `: direct` is an error.
- `.global` symbols become exports or imports once all input has been
  read, before layout, so instructions using an undefined `.globaldp`
  symbol get direct addressing. `.global name = expr` and `.globaldp
  name = expr` define and export, as the plan decided; ca65 2.19 accepts
  `=` only with `.export` and `.exportzp`.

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
- **Default:** until a `.setdp` appears, the assembler assumes DP = 0 (the
  register's value after reset; the same default as lwasm and most Motorola
  assemblers), so `lda $10` uses direct addressing. This default affects only
  the choice of direct addressing for absolute addresses. It creates **no**
  linker assertions, so code that uses a direct segment placed elsewhere
  (e.g. at `$2000`) without any `.setdp` still links. Only an explicit
  `.setdp` creates assertions.

Details decided in review of #19:

- `.setdp page` takes a page number from 0 to 255, as lwasm's `setdp`
  does: a constant known when the line is read. `.setdp "SEG"` names a
  segment; if this file has a segment of that name it must be direct,
  and `ld69` checks that it is.
- Under `.setdp page`, an absolute address known while assembling and in
  that page gets direct addressing. Every link-time direct reference (a
  direct symbol, `<expr`, or an instruction that has only direct
  addressing) gets a page assertion (see "Object file format").
- Under `.setdp "SEG"`, absolute addresses get direct addressing only
  when forced, since the page isn't known; link-time direct references
  get page assertions for SEG.
- Without `.setdp`, nothing creates assertions, including instructions
  that have only direct addressing (bit operations, `OSIZE_DIRECT_PAGE`),
  which until milestone 3 check constant values against page 0.

How it works (milestone 3, task 11; `directive.c`, `asm.c`, `objout.c`,
`link.c`):

- `.setdp` holds from where it appears, through included files, and in
  a macro expansion as it is when the macro is called. There is no way
  back to the default: `.setdp 0` is an explicit page, with assertions.
- Each operand that may be direct keeps the `.setdp` in effect where it
  was written (`AsmDp` in `Sizable` and `Fixup`), so relaxation and
  fixups resolved after the whole source is read use the right page.
- `.setdp page` must be a constant from 0 to 255, known when the line
  is read. lwasm keeps the low byte of any constant, so its `setdp
  $2000` silently means page 0; ca69 reports it, suggesting `$20`.
- Under `.setdp "SEG"`, unforced constant addresses use extended
  addressing (or direct, for instructions that only have it). Every
  direct operand gets a page assertion for SEG, constant or not: the
  page isn't known while assembling, so a forced `<$2012` is checked by
  the linker too.
- Under `.setdp page`, constant direct operands are checked while
  assembling, and link-time ones get a page assertion with the page.
- A segment this file has that a `.setdp "SEG"` names must be direct;
  this is checked once the source is read, so the segment may come
  later, and reported at the name in the `.setdp`.
- Assertions go to the object file in order of source position (file,
  then line and column), since page assertions for operands known only
  after layout are made then.
- `ld69` reports a failed page assertion at the operand: "address
  $2105 is not in the direct page of 'DPVARS' ($2000-$20FF)", or
  without a segment, "address $2105 is not in the direct page
  ($2000-$20FF)", as ca69 says for a constant. A segment named by
  `.setdp` that isn't in the configuration, or isn't direct (an
  optional segment no object has is neither), is reported once per
  object.

### Instruction sizing and forward references

Three kinds of operand have a size the assembler chooses:

- memory operands: direct (8-bit) or extended (16-bit);
- indexed offsets: none (`,R`), 5-bit, 8-bit, or 16-bit;
- PC-relative indexed offsets (`n,PCR`): 8-bit or 16-bit.

Branches are not sized automatically; short and long branches are separate
instructions (`bra`/`lbra`).

**Decision: relaxation within each source file** (lwasm-like rather than
ca65's decide-once model), so that forward references such as
`leax table,pcr`, which are very common in position-independent 6809 code,
get the smallest form without being forced by hand.

- Each sizable instruction starts at its smallest form. After the whole
  file is parsed, each segment is laid out repeatedly, and any instruction
  whose operand doesn't fit its current form is enlarged, until nothing
  changes. Sizes only ever grow, so the process always terminates (alignment
  padding is recomputed on each pass and doesn't affect this).
- Sizes forced by the programmer are never changed. A forced size that
  doesn't fit is an error.
- What relaxation can resolve: constants defined anywhere in the file,
  differences between labels in the same segment, and PC-relative targets
  in the same segment.
- What it can't, because the value is only known at link time: imported
  symbols, labels in other segments, and the absolute addresses of
  relocatable labels. These get the largest form, except that symbols with
  the direct address size (labels in direct segments, `.importdp`,
  `.globaldp`) use direct addressing.
- Consequences:
  - Expressions that depend on code size (e.g. `end - start`) are known
    only after layout. Data directives may use them (they become values
    after layout), but `.if`, `.res` counts, and other places that need a
    constant while parsing may not, as in ca65.
  - Listings are produced after layout.
  - Object files contain final sizes; the linker does no relaxation.
- lwasm differs: since lwtools 4.14 its default (pragma `forwardrefmax`)
  gives every forward reference the largest form, as two-pass assemblers
  do. With `noforwardrefmax` it relaxes too, but doesn't always find the
  smallest form (it sometimes gives `n,PCR` 16 bits where 8 fit), and
  lwasm 4.23 can emit wrong code: an unforced operand that was direct
  while its label was below $100 stays direct after the label moves past
  $FF, keeping only the low byte (`jsr target` with `target` at $0100
  assembles as `jsr $00`). So ca69's layout is checked against lwasm by
  forcing ca69's chosen sizes in lwasm's input, not by comparing the two
  layouts.

How it works (milestone 1, task 7; `asm.c`):

- An instruction whose operand value is known when it is read gets its
  size then, as before relaxation. One whose value isn't known yet
  becomes a *sizable fragment* holding its forms, smallest first (e.g.
  direct then extended; `,R`, 5-, 8- then 16-bit offsets). A PC-relative
  operand is also sizable when its own address isn't known. Instructions
  whose size can't vary (branches, forced sizes, immediates) are fixed
  bytes with fixups as before.
- Addresses after the first sizable fragment aren't known until layout:
  labels there record their fragment and offset, and `*` becomes a hidden
  label at the statement. Constants that depend on them stay pending.
- Layout gives each fragment an address, gives those labels provisional
  values, and enlarges any sizable instruction whose value doesn't fit
  its current length, repeating until nothing grows. Constants that
  depend on provisional values are evaluated afresh in each pass, and
  errors during passes (say, a division by zero that goes away once sizes
  settle) aren't reported; only the final values are checked.
- Because sizes never shrink, an operand whose value moves back toward
  zero during layout can keep a larger form than its final value needs.
  Addresses only increase as instructions grow, so a distance between
  two points in the code only gets longer: a label relative to the
  instruction (`label,PCR`) or a difference of labels. An operand that
  adds a constant to such a distance can get shorter, as can a
  PC-relative operand with a constant target: `C,PCR`, or `L+167,PCR`
  where `L` is behind the instruction and the target is ahead of it.
  Those can keep a 16-bit offset where 8 bits would fit. The result is
  always correct, just not always minimal; in random tests this happened
  in about 1 program in 200. Decided in review of #10: accept this, with
  no shrink pass (which would need a guard against sizes oscillating); a
  forced `<` gives the short form where it matters.
- A shrink pass remains possible later. Sizable instructions keep every
  form and their expression until the code is placed, and nothing keeps
  values that layout can still change, so it would be confined to
  `layout()`: after the growth loop gives a correct layout, save each
  sizable instruction's length, try smaller forms that fit, run growth
  again, and keep the result only if it is consistent and smaller
  (otherwise restore the saved lengths). To keep this possible, nothing
  may act on layout-dependent values during a pass (no `.if` or `.res`
  on them, as already decided), and termination must not rely on
  anything but sizable instructions only growing (alignment padding
  can already shrink).
- Running past $FFFF because instructions grew is reported after layout,
  at the first statement that crosses it.
- `.align` whose address isn't known when it is read (after a sizable
  instruction) is a fragment too; each pass of layout works out its
  padding from its address (milestone 3, task 2). The padding can
  shrink as instructions before it grow, which doesn't affect
  termination: only instructions growing makes layout repeat. `.res`
  with a count known when it is read has a fixed length, so it is a
  fragment only when uninitialized (its bytes aren't in the code).
  After layout, each segment lists its runs of initialized bytes.

### Statements and operand values

- A line is `[label:] [mnemonic [operand]]` or `name = expression`
  (`:=` is accepted too). As in ca65, an identifier at the start of a line
  that is a mnemonic of the selected CPU is always an instruction, so
  such a name can't be defined there as written; `::name:` or
  `::name = ...` (the global scope's name) defines it, and elsewhere,
  in operands and expressions, it is an ordinary name. Register names
  are ordinary names everywhere. Mnemonics are case-insensitive; symbol
  names are not.
- A `=` constant whose expression refers to symbols defined later keeps
  the expression and is evaluated when first needed; circular definitions
  are errors. `*` in it means the address of the defining statement.
- Operand ranges: 8-bit operands (immediate bytes) accept -128 to 255;
  16-bit operands (immediate words, addresses) accept -32768 to 65535.
  lwasm doesn't check 16-bit values; ca69 reports them as errors, with no
  option to turn the check off (decided in review of #6). Truncate
  explicitly with `.loword()` or `& $FFFF`, as with `.lobyte()` for bytes.
- Inherent instructions with an operand are errors (lwasm treats the
  operand as a comment).

### Expressions

- Values are **32-bit signed** integers, and all arithmetic **wraps modulo
  2^32**, so results are identical on every platform. (ca65 evaluates with
  "at least" 32 bits; fixing the width makes behavior deterministic.)
- Division and `.mod` truncate toward zero; division or modulo by zero is
  an error. `<<` / `>>` by 32 or more give 0 (or -1 for `>>` of a negative
  value); a negative count shifts the other way. `>>` is arithmetic.
- Comparisons and boolean operators yield 1 or 0.
- Operator precedence follows ca65, lowest first: `!` `.not`; `||` `.or`;
  `&&` `.and` `.xor`; comparisons; `+ - |`; `* / .mod & ^ << >>`; unary.
  As in ca65, `!` applies to a whole expression (`a && !b` must be written
  `a && (!b)`).
- Functions available so far: `.lobyte`, `.hibyte`, `.bankbyte`,
  `.loword`, `.hiword`, `.min`, `.max`, `.strlen`. Functions that need the
  symbol table (`.defined`, `.sizeof`, ...) come with it.
- The parser hands each symbol reference (`name`, `a::b`, `::name`,
  `@local`, `:+`) to a callback that returns a handle, so the symbol table
  can be built separately. Evaluation reports a value as known, unknown
  (depends on an undefined symbol or the program counter), or an error.

### Segments and relocatable values

Decided in review of #11. Linking two modules needs relocatable segments
and `.import`/`.export`, so their minimal forms are part of milestone 2:

- `.segment "NAME"`, without attributes (`: direct` comes with direct
  segments in milestone 3). Code before any `.segment` is in `CODE`, as
  in ca65.
- `.import name[, name...]` and `.export name[, name...]`. Not
  `.export name = expr`, `.global`, or the `dp` forms (milestone 3).

**Relocatable values.** An expression evaluates to a *linear form*: a
constant plus a sum of terms `coefficient × base`, where a base is a
segment of this file or an imported symbol (ca65 does the same). A label in a relocatable segment is `segment + offset`.

- No terms: a constant, as today. So `end - start`, `bra label` and
  `label,PCR` within one segment are known at assembly time, and range
  errors are reported then.
- Anything else is known only at link time: the operand becomes a fixup
  and its expression goes into the object file as a tree. The linker
  evaluates any tree, so `.hibyte(label)` or `label * 2` work too. A
  sizable instruction whose operand isn't constant takes its largest form
  (or direct for direct symbols, in milestone 3), as already decided.
- So operators that aren't linear (`.hibyte`, comparisons, `*` of two
  non-constants) on a relocatable value are not assembly-time errors;
  the expression is just evaluated at link time.

How it works (milestone 2, task 1; `expr.c`, `symtab.c`, `asm.c`):

- `expr_eval_value` gives an `ExprValue`: a constant and up to four
  terms (base, coefficient). Bases are symbol handles: a segment's
  hidden `SYM_SEGMENT` symbol (and, from task 2, imports). A label in a
  relocatable segment has the segment's base and its offset as value.
  `+`, `-`, negation and multiplication by a constant combine terms; any
  other operator on a value with terms gives `EVAL_LINK`, as does a value
  with more than four bases (rare; the linker still evaluates it).
  Statuses combine as error, then unknown, then link time. Division by a
  constant zero is an error at assembly time even when the dividend is
  a link-time value.
- `expr_eval` still gives only constants: a value with terms is
  `EVAL_LINK`. An equate whose value isn't a constant keeps its
  expression and is evaluated each time it is used.
- A relative operand's target (branches, `n,PCR`) is evaluated as an
  offset in the segment: known if its only term is the current segment's
  base, with coefficient 1. Any other target, including a constant
  address from relocatable code, is a link-time value.
- Fixups whose value is `EVAL_LINK` after layout are marked `link`, with
  their bytes left as 0, for the object writer (task 4). Their range
  checks are the linker's. That includes the direct-page check of
  `OSIZE_DIRECT_PAGE` and `.setdp`, which for link-time values becomes
  a linker assertion in milestone 3; until then it isn't checked.
- `*` in relocatable code is always a hidden label at the statement.

Segments and directives (milestone 2, task 2; `asm.c`, `directive.c`,
`symtab.c`):

- Each segment (`AsmSegment`) has its own code, fragments, fixups and
  program counter. `CODE` is the first. All segments are relocatable;
  `.org` makes regions of them absolute (milestone 3, task 7). Statements and
  labels record their segment. A relative operand is known when
  assembling only if its target is in the operand's own segment.
- Layout relaxes all segments in one loop rather than one segment after
  another, since a constant used in one segment can depend on the sizes
  of instructions in another (`size = e - s` with `s` and `e` in DATA,
  used by `lda #size` in CODE).
- Directives are case-insensitive and dispatched by name from a table in
  `directive.c`; any other `.name` at the start of a statement is
  "unknown or unsupported directive". A label before a directive belongs
  to the segment current before it, so `l: .segment "DATA"` defines `l`
  in the old segment, as in ca65.
- Segment names are identifiers (a letter or `_`, then letters, digits
  and `_`), as in ca65 and in ld65 config files.
- An imported symbol (`SYM_IMPORT`) is a link-time base, like a segment's
  start, so `jsr f` takes the extended form and `g - f` is left for the
  linker. Importing twice is allowed (as in ca65). Errors: importing a
  symbol that is defined or exported, defining or exporting one that is
  imported, and exporting one that is never defined. An exported
  symbol may be any label or `=` constant, whatever its value.

**Absolute code.** `AsmOptions.absolute` and `org` stay, as options
for an implicit `.org org` at the start of `CODE` (milestone 3, task 7;
before that they made `CODE` an absolute segment); golden tests and unit
tests keep using them. The `ca69` command line has no `--org`.
`--dump-code` prints addresses, which outside `.org` regions are
segment offsets, and `..` for bytes the linker fills in.

### Milestone 3 directives

Decided in review of #19. Besides the milestones table's row 3,
milestone 3 includes `.include`/`.incbin` with `-I`, `.setcpu`,
`.feature lt_gt_bytes` with `--feature`, `.res`/`.align`, `type = bss`
in `ld69`, `.export name = expr`, and `.error`/`.warning`/`.out` with
`-D name[=value]`.

**Input files** (milestone 3, task 4; checked with ca65 2.19):

- `.include "file"` reads the file's lines next; `.incbin "file"[,
  start[, size]]` emits its bytes, from `start` (0 to its length) for
  `size` bytes (to its end by default); both must be constants known
  when the line is read.
- A file name that isn't absolute is looked for in the directory of
  each file being read, innermost first, then in each `-I` directory
  (`--include-dir`) in order, as ca65 does. The working directory isn't
  searched unless it is one of those. ca65 has a separate
  `--bin-include-dir` for `.incbin`; `-I` served both here until
  milestone 4, which follows ca65 (see "Milestone 4 outputs").
- Names starting with `./` or `../` get no special treatment: they are
  searched like any other relative name, so `./x.inc` isn't tied to the
  including file's directory (if it isn't there, the search goes on) and
  neither is ever relative to the working directory. ca69 and ca65 2.19
  were checked to agree on the same file tree (review of #23).
- Includes may be nested 32 deep, which stops a file that includes
  itself (ca65 runs out of open files instead).
- Each file is read whole, and its tokens come from a stack of
  scanners under the token reader (`src/ca69/input.c`); a file's end
  returns to the file that included it.
- `.feature` takes a list, `name [+|-]`, as ca65 does; only
  `lt_gt_bytes` is known, and other ca65 features are reported as not
  supported. `--feature lt_gt_bytes` sets it from the start.

**Data directives.**

- `.byte` (`.byt`): values from -128 to 255 (`BYTE` fixups); a string
  gives its characters' bytes, as written (no `.charmap` yet).
- `.word` and `.addr`: 16 bits, **big-endian** as the 6809 reads them
  (ca65's are little-endian because the 6502 is), from -32768 to 65535
  (`WORD`). `.dbyt`, ca65's big-endian word, is a synonym. No
  little-endian directive until something needs one.
- `.dword`: 32 bits, big-endian (`LONG`).
- `.lobytes`, `.hibytes`: the low or high byte of each value.
- `.asciiz`: the strings' bytes, then one 0 after the last (as ca65
  2.19: `.asciiz "ab","c"` is `61 62 63 00`).
- In a list, `*` is the address of the value it is in, not of the
  statement (as ca65 2.19: `.word *, *` at $1000 is $1000, $1002).
  A string is a value of its own: `.byte "a"+1` is an error, as in ca65.
- `.res count[, fill]`: `count` a constant known when the line is read,
  0 to 65536. Without `fill` (0 to 255) the space is uninitialized, as
  in ca65 (see "Object file format" and "Linker").
- `.align n[, fill]`: `n` a constant power of two from 1 to $10000.
  Pads to a multiple of `n` from the segment's start and raises the
  segment's alignment to `n`; in an `.org` region, pads to a multiple
  of the address. Without `fill` the padding is uninitialized.
- No Motorola names (`fcb`, `fdb`, `fcc`, `rmb`); macros can supply
  them.

**`.org`.** As in ca65 (checked with 2.19): `.org addr` makes the
addresses of the code that follows absolute, starting at `addr`, and
`.reloc` returns to relocatable addresses. The bytes stay in the current
segment, which the linker places like any other: `.org` changes only
the addresses code is assembled for (code that is copied to RAM to
run). Labels in an `.org` region are constants, so objects need no
absolute segments. Code goes at a fixed address by placing its segment
with `start =` in the config. Nothing checks that a segment is placed
where its `.org` says, since copied code would fail such a check.
lwasm's placing `org` doesn't fit the ld65 model and was rejected.

Details (milestone 3, task 7; `asm.c`):

- Each segment has its own region, as with ca65's `.feature
  org_per_seg`. By default ca65's `.org` is global: after `.org $8000`
  in `CODE`, switching to `DATA` keeps absolute mode, and `DATA`'s code
  continues at `CODE`'s absolute PC. That was judged a trap (review
  question in task 7). `.feature org_per_seg` (and `--feature
  org_per_seg`) is accepted, as already on; turning it off is an error.
- `.org addr` takes a constant known when the line is read, 0 to $FFFF,
  and may follow another `.org` directly. `.reloc` outside a region does
  nothing (as in ca65). After `.reloc`, addresses are offsets in the
  segment again, continuing after the region's bytes.
- A label on the `.org` line (`l: .org $8000`) is at the address before
  it, as in ca65.
- Code past $FFFF in a region is an error ("code extends past address
  $FFFF"); ca65 allows it, having 24-bit addresses.
- `.align` in a region pads to a multiple of the address, and doesn't
  raise the segment's alignment (ca65 raises it, though the padding
  doesn't depend on where the segment goes).
- Branches and PC-relative operands within a region are resolved by
  `ca69`; between a region and relocatable code (or another region's
  segment) they are left for the linker, as `target - address of the
  next byte`, that address being a constant in a region.
- Each fragment records whether it is in a region, and `.org` and
  `.reloc` start a fragment that begins one; layout tracks each
  fragment's offset in the segment and its address separately. Within a
  region, addresses are known from its start until its first fragment
  whose length layout works out, whatever came before it.

**Cheap locals and unnamed labels.** As in ca65 (checked with 2.19):

- A cheap local's scope runs from one definition of an ordinary symbol
  to the next: a label, and also a `=` constant (`c = 5` between `@x:`
  and `jmp @x` makes `@x` undefined).
- A macro expansion doesn't start a scope: a cheap local in a macro body
  clashes with one of the same name around the call. Macros use
  `.local` or unnamed labels.
- `:` defines an unnamed label; `:+` and `:-` refer to the next and
  previous one, `:++` and `:--` to the one after that, and so on. A
  reference with no such label is an error at the reference.
- Neither can be exported or imported.

Details checked with ca65 2.19 in milestone 3, task 3:

- A cheap local before the first label or constant is an error (ca65:
  "No preceeding global symbol").
- A cheap local can be a constant (`@x = 5`); that doesn't start a
  scope. `.import` doesn't either. Scopes don't depend on segments.
- A constant's expression is read before the constant is defined, so
  `c = @x` refers to the `@x` of the scope before `c`. A label is
  defined before the rest of its line, so `l: bra @x` refers to `l`'s
  scope, and `: bra :-` branches to itself.
- An undefined cheap local is reported as an undefined symbol at its
  first reference, once the file has been read. A missing unnamed label
  after a reference is reported then too; one before it, at once.
- ca65's warning for an unnamed label that nothing refers to is left
  out.

**Conditionals.**

- `.if expr` needs a constant known when the line is read; a symbol not
  yet defined is an error, not false. `.elseif`, `.else` and `.endif` as
  in ca65.
- `.ifdef name` and `.defined(name)` (also `.def`): the name is defined
  (a label or constant, not an import: revised in milestone 3, task 5,
  to match ca65 2.19) at that point in the file. Testing a name makes no
  reference to it. `.ifndef name` is the opposite, as for include
  guards: `.ifndef ACIA_H` / `ACIA_H = 1` / ... / `.endif`. Cheap locals
  can be tested. `.ifconst expr` / `.ifnconst expr` and `.const(expr)`:
  whether its value is a constant known at that point (a relocatable
  address isn't).
- A conditional must end in the file it starts in; one left open is an
  error at its `.if`, and an `.endif` (or `.else`, `.elseif`) for a
  conditional of another file is an error too.
- `.error "msg"` and `.warning "msg"` report the message at the
  directive; `.out "msg"` prints it on standard output. `-D
  name[=value]` (also `-Dname`) defines a constant before the first
  line: 0 without a value, as in ca65 (revised in task 5; the plan had
  1), and otherwise decimal, `$hex` or `0xhex`, optionally negative. It
  doesn't start a scope for cheap locals.
- Not now: ca65's CPU conditionals (`.ifp02` and so on).

How it works (task 5; `src/ca69/cond.c`), checked with ca65 2.19:

- Lines in a branch that isn't assembled are skipped unread, except that
  a conditional directive at the start (or after a label, which isn't
  defined) keeps track of nesting. A `.elseif` after the branch taken
  isn't read either.
- As in ca65, `&&` and `||` evaluate both sides, so `.if .defined(c) &&
  c > 1` is an error when `c` isn't defined; nest the tests instead.
- Each file ends with its own end-of-file token, so the conditionals
  opened in it can be checked before reading goes on in the file that
  included it.

**Macros.**

- `.macro name [param, ...]` ... `.endmacro` (or `.endmac`); `.exitmacro`
  (`.exitmac`) leaves an expansion early.
- The body is stored as tokens when defined and replayed at each call,
  with parameters replaced by the call's argument tokens, so the `<`/`>`
  mode at expansion applies.
- Arguments are separated by commas; `{...}` groups an argument that
  contains commas, as in ca65. Missing arguments are empty
  (`.paramcount`, `.ifblank`, `.ifnblank`, `.blank()`).
- `.local name[, ...]` makes names unique to each expansion.
- Macro names are case-sensitive, like symbols. A macro named like a
  mnemonic of the selected CPU or a directive is an error, as in ca65.
- A label before a call (`l: m`) is defined at the call. Macros may call
  other macros; more than 256 nested expansions is an error.
  Diagnostics inside an expansion name the line in the body, with a note
  at the call.
- Later: `.define`, `.delmacro` and `.repeat` came in milestone 6, task
  1, and `.match`/`.xmatch` come in task 2 (see "Text and tokens
  (milestone 6)"); `.macpack` isn't planned.

Details checked with ca65 2.19 in milestone 3, task 6 (`src/ca69/macro.c`):

- Arguments replace parameters as tokens, so `m 1+1` with `.byte p * 2`
  gives 3. Commas inside `{}` don't separate arguments, and braces
  around a whole argument are taken off; parentheses don't group.
- `.paramcount` is the number of arguments written, empty ones
  included: 0 for `m`, 2 for `m 1,` and `m ,2`, 3 for `m ,,`.
  Missing arguments are empty. More arguments than parameters is an
  error.
- `.ifblank`/`.ifnblank` take the rest of the line, and `.blank(...)`
  the tokens in its parentheses; `{}` alone counts as blank. `.mac`,
  `.endmac` and `.exitmac` are accepted, as in ca65.
- `.local` lines can be anywhere in the body and apply to all of it.
  Each call gets its own copy of the names (`name#n`, which no source
  can write).
- A macro name at the start of a line is always a call, as in ca65:
  with macro `m`, `m: nop` is a call with too many arguments.
- A macro can't be defined inside another (ca65 reports it at the
  inner `.endmacro`); one in a branch that isn't assembled isn't
  defined.
- A conditional must end in the expansion it starts in, as in a file;
  `.exitmacro` closes those opened in its expansion.
- An `.include` in a macro body is looked for from the files being read
  at the call, not the file that defined the macro.
- The note at the call comes from a context hook in `diag` while the
  input stack is live; errors found after reading (fixup ranges,
  undefined symbols) are at the body's line without the note.

**Assertions.** `.assert expr, action[, "message"]` with ca65's actions:
`error` and `warning` are checked by `ca69` when `expr` is a constant
and by `ld69` otherwise; `lderror` and `ldwarning` always by `ld69`.

How it works (milestone 3, task 10; checked with ca65 and ld65 2.19;
`directive.c`, `asm.c`, `objout.c`, `link.c`):

- Action names are matched ignoring case, as in ca65. The action is
  required and the message must be a string; anything after it is an
  error ("expected end of line"), as in ca65.
- `ca69` checks `error` and `warning` assertions once the whole source is
  read and laid out, as ca65 does at the end of assembly: a constant
  defined after the `.assert`, and a difference of labels around
  instructions that relaxation sizes, count as constants. Errors in the
  expression (an undefined symbol, division by zero) are reported then.
- Like ca65, `ca69` never checks `lderror` or `ldwarning`, even with a
  constant value: they go to the object file as written.
- Messages are at the start of the expression, "file:line:col: error:
  message" (ca65 and ld65 give only the line), with "assertion failed"
  when there is no message. An empty message (`""`) counts as none;
  ca65 prints an empty message (decided by the user in review of #29).
- `ld69` checks every object's assertions in order, after the fixups,
  and reports every failure (ld65 stops at the first failed error). A
  failed warning doesn't fail the link.

### Object file format

- Designed so `ar69` libraries can index exports for selective linking.
- The format and the linker are designed for milestone 3's additions
  (address sizes, assertions, `bss` segments) but implement only what the
  assembler can produce; the rest arrives with the assembler features.

**Encoding.** Binary, little-endian, fixed-width u8/u16/u32 fields (no
variable-length integers: files are small, and a fixed layout is easier
to debug). A header (magic `CA69`, major and minor
version) and a section directory (id, offset, size); readers skip
sections they don't know. A minor version adds sections; a major version
is incompatible, and readers reject other majors. All strings are in one
string section and referenced by index. The spec lives in
`docs/OBJECT.md`. Until the format is published, it changes in place
and stays version 1.0 (decided in review of #19).

Existing formats were considered and rejected (in review of #11), in
favor of our own with ld65's overall structure:

- **lwtools (LWOBJ16).** The only one with 6809 users, so adopting it
  would let `lwlink` and `ld69` exchange objects with `lwasm`. But it
  can't carry what the plan needs: no source positions (linker errors
  couldn't name `file:line`), 16-bit integers in expressions (ours are
  32-bit), no alignment, no address sizes (so no direct-page checks), no
  range-check kinds (an 8-bit reference just keeps the low byte), exports
  only as plain section offsets, no assertions, and no way to extend it
  beyond the section flag bytes. Each of those would be a ca69-only
  extension, and then the files wouldn't be lwtools objects anyway.
- **ca65/ld65.** Closest in content (named segments, expression trees,
  source positions, assertions, extensible), and ours borrows its
  structure. Adopting it as-is buys little: its value would be using
  ld65/od65/ar65 on our objects, which `ld69` exists to replace. It is
  an internal format, documented only by the cc65 source and re-versioned
  with cc65 releases. Its address sizes and fragment kinds are the 6502's
  (zeropage/absolute/far, little-endian values), with no counterpart for
  big-endian words, 5-bit offsets in a postbyte, or 64K-wrapping offsets.
- **o65.** A relocatable *executable* format for 6502 loaders: four fixed
  segments (text, data, bss, zero) rather than named ones, relocations
  that add a base to the stored value (no expression trees or range
  checks), little-endian words, no source positions. A poor fit for
  ld65-style linking.

If interoperating with lwtools turns out to matter, `ld69` could later
read LWOBJ16 as an additional input format without constraining ours.

**Segment contents.** Each segment in an object is its bytes (with
zeros where fixups go) plus a list of fixups (offset, kind, expression,
source position), not ld65's stream of literal/expression/fill
fragments. Easier to write, dump and apply. A segment also records its
name, alignment (the largest `.align` in it, or 1) and address size
(absolute until direct segments exist).

Decided in review of #19: segments carry uninitialized space (`.res`
and `.align` padding without a fill value). A segment is its size plus
a list of initialized runs (offset, bytes); bytes in no run are
uninitialized, and fixups lie in runs. Objects stay small however much
`.res` there is. ca65 does the same with fill fragments. Adjacent runs
are joined when they are added, so `od69` shows each stretch of
initialized bytes once, and uninitialized ranges as `XXXX-YYYY:
uninitialized` (milestone 3, task 2).

**Fixup kinds.** The linker knows only where a value goes and what
range it accepts:

| Kind | Stores | Accepts |
|---|---|---|
| `BYTE` | 8 bits | -128 to 255 |
| `SBYTE` | 8 bits | -128 to 127 |
| `WORD` | 16 bits | -32768 to 65535 |
| `WRAP16` | 16 bits | any value, modulo 64K (long branches, 16-bit PCR) |
| `LONG` | 32 bits | any |
| `OFFSET5` | low 5 bits of the byte | -16 to 15 |
| `DIRECT` | low byte of a 16-bit address | 0 to 65535 |

Multi-byte values are big-endian, as on the 6809. Relative operands
become ordinary expressions,
`target - (segment + offset of the next byte)`, so the linker has no
notion of a program counter. The page check of `OSIZE_DIRECT_PAGE` and
`.setdp` becomes a linker assertion in milestone 3.

**Expressions.** Prefix order, one u8 node tag then
its operands: constant (i32), import (index), segment (index of one of
this object's segments: the address where this object's piece of that
segment is placed), and the unary/binary operators of `ExprOp`. When
writing, labels become `segment + offset` and `=` constants are
substituted by their expressions, so the object has no local symbols.
`expr.c`/`expr.h` move to `src/common` with a new `EXPR_SEGMENT` leaf;
the linker evaluates with an `ExprEnv` that maps import handles to
resolved values.

**Symbols and other contents.** Milestone 2 writes imports (name,
address size, position of the `.import`) and exports (name, address
size, expression, position) only. Source file names are stored as given
on the command line, for diagnostics; no sizes or timestamps. Local
labels (for map and label files), line tables and assertions are added
as new sections when milestones 3 and 4 need them, which is what the
section directory is for.

**Assertions** (decided in review of #19) are a new section (id 6).
Each entry has a kind, an action (error or warning), a position, and
the kind's operands:

- kind 1: an expression that must not be 0, and a message (may be
  empty, giving "assertion failed"); task 10, specified in `OBJECT.md`;
- kind 2, for `.setdp`: an expression for an address, and a page: a
  constant, or the name of a segment (task 11, specified in
  `OBJECT.md`).

The page check is its own kind because `.setdp "SEG"` may name a
segment this object has no bytes in, and an object's expressions can
only refer to where *its own* piece of a segment is placed, which for an
empty piece can be just past the end of the segment, in the next page.
Naming the segment lets `ld69` use the segment's start, and say what
went wrong (the message names the address, not the symbol: see
"`.setdp`").
`od69` prints the section.

How it works (milestone 2, task 3; `docs/OBJECT.md` is the
specification, `src/common/objfile.c` the implementation):

- The in-memory model (`ObjFile`) is shared by the assembler, linker and
  `od69`. Expressions are ordinary `Expr` trees whose leaves are
  constants, imports (`EXPR_SYMBOL`, indexing the object's imports) and
  segments (`EXPR_SEGMENT`, a new leaf kind indexing the object's
  segments). Positions are ordinary `SrcPos` values: the encoder writes a
  table of the source files they refer to, and the decoder registers
  those names with `srcfile_add`, so diagnostics from the linker name
  the source file and line like the assembler's.
- Operator nodes carry no positions in the file; the decoder gives every
  node of an expression the position of its fixup or export, which is
  where a link-time error (a value out of range, division by zero) is
  reported.
- The decoder reads sections in dependency order (strings, files,
  imports, segments, exports), whatever their order in the file, and
  rejects anything the spec doesn't allow, reporting the first problem as
  "not a valid object file". Counts are checked against the section's
  size before anything is allocated, and expressions may nest at most
  1000 deep (the encoder enforces the same limit).
- The encoder always writes all five sections, in id order; the string
  table starts with the empty string.

What `ca69` writes (milestone 2, task 4; `src/ca69/objout.c`):

- Segments that have bytes, or that an expression refers to (an empty
  segment with an exported label), in the order the source first uses
  them; `CODE` is left out when nothing is in it. Alignment is 1 and the
  address size absolute until milestone 3.
- Fixups the assembler marked `link`. Each expression is written as its
  linear form when it has one (`(+ [CODE] 3)`, `(- g f)`), and otherwise
  as a tree with `=` constants substituted and labels as segment +
  offset.
- Relative operands become `target - (segment + offset of the next
  byte)`: `WRAP16` for 16-bit offsets, and for 8-bit ones `SBYTE` of
  `((d + $8000) & $FFFF) - $8000`, so that they wrap around 64K as they
  do when the assembler resolves them. (A 16-bit relative target is no
  longer checked against -32768..65535 when the linker resolves it; the
  offset is the same either way.)
- Imports that an expression uses, in order of first use; unused
  `.import`s are left out, as in ca65. Exports in the order the symbols
  first appear in the source.
- `ca69` writes nothing after an error, or with `--dump-code` or
  `--dump-tokens`. Labels in `.org` regions are written as constants
  (milestone 3, task 7).
- `od69` prints an object with `obj_print` (`src/common/objprint.c`): one
  line per segment, row of 16 bytes, fixup, import and export, with
  expressions in prefix form, imports by name and segments as `[NAME]`.

### Linker (`ld69`)

- ld65-style config: `MEMORY`, `SEGMENTS`, `FILES`, `SYMBOLS`.
- Concatenates same-named segments, places them in memory areas, enforces
  alignment and the direct-page rule, resolves symbols, evaluates fixup
  expressions with range checks, and evaluates assertions.
- Output formats: **raw binary**, **Motorola S-records**, **Intel HEX**.
- Additional outputs: **map file**, **label/symbol file**.

**Config subset (milestone 2).** ld65 syntax:

```
MEMORY {
    ROM: start = $8000, size = $8000, file = %O, fill = yes, fillval = $FF;
}
SEGMENTS {
    CODE: load = ROM, type = ro;
    DATA: load = ROM, type = rw, align = $100, optional = yes;
}
```

- `MEMORY`: `start`, `size`, `file` (a string, or `%O` for `-o`'s
  name; `""` for no output), `fill`, `fillval`, `type` (accepted, `ro`
  or `rw`).
- `SEGMENTS`: `load`, `type` (`ro`, `rw` or `bss` (milestone 3, task
  2), and no direct type: see "Direct page segments"), `align`,
  `start`, `optional`, `define`.
- Values are numbers (`$hex`, `%binary`, decimal) and names only;
  expressions and the `SYMBOLS` section come later, as do `run` (copying
  from ROM to RAM), `offset`, `align_load`, `bank`, `FILES` (output
  format, milestone 4) and `FEATURES`. (Expressions, `SYMBOLS` and
  `FEATURES` came in milestone 9, task 1: see "Expressions and symbols
  in the configuration as built"; `run`, `offset`, `align_load` and a
  segment's `fillval` in task 2: see "Load and run addresses as
  built". `bank` stays out.)

How the config is read (milestone 2, task 5; `src/ld69/config.c`):

- As in ld65, section, attribute and keyword names (`MEMORY`, `start`,
  `yes`, `ro`) are matched ignoring case; memory area and segment names
  are not. Commas between attributes are optional, `#` starts a
  comment, and strings have no escapes. Booleans are `yes`/`no` (or
  `true`/`false`).
- A section may appear more than once, and a segment may name a memory
  area defined later in the file (ld65 requires `MEMORY` first).
- `start` and `size` are required for a memory area and `load` for a
  segment. A memory area must fit in 64K: `start` at most `$FFFF`,
  `start + size` at most `$10000`. `fillval` is at most `$FF`; `align`
  is a power of two up to `$10000`. Without `file` an area goes to the
  output file, as with `%O`.
- Parsing stops at the first syntax error. Everything else (values out
  of range, a missing or repeated attribute, an unknown load area, a
  name defined twice, an ld65 section or attribute not supported yet)
  is reported and parsing goes on, so one run shows every such
  problem.
- Whether a segment's `start` lies in its area, and the interaction of
  `start` with `align`, are placement checks (task 6).

**Placement and output.** Segments are placed in the order
`SEGMENTS` lists them within each memory area; pieces of a segment from
several objects are concatenated in command-line order, each aligned to
its own alignment. Errors: a segment in an object but not in the config,
a non-optional segment that is missing, a segment that overflows its
area or overlaps another (`start`). Gaps between segments are filled
with the area's `fillval` (default 0); the area is padded to `size` only
with `fill = yes`.

Uninitialized space and `bss` (decided in review of #19, after checking
ld65 2.19, which writes `fillval` for `.res` space in `ro`/`rw`
segments, even at the end of an area, and writes nothing for `bss`):

- `ld69` gives uninitialized bytes the area's `fillval` wherever the
  image includes them, as ld65 does. Unlike ld65, an area's image ends
  at its last initialized byte (unless `fill = yes`), so trailing `.res`
  space isn't written: a segment made only of `.res`, last in its area,
  works as a `bss` segment even without `type = bss`. Milestone 4's
  S-record and Intel HEX files can leave out uninitialized bytes
  anywhere.
- `type = bss` makes initialized bytes in the segment an error, naming
  the object and segment (ld65 warns and drops them). It changes nothing
  in the output.

How linking works (milestone 2, task 6; `src/ld69/link.c`):

- `ld69` reads the config, then every object, then links: each object
  segment goes to the configured segment of the same name, the
  segments are placed area by area, the bytes are copied into an image
  per area (gaps hold `fillval`), and the fixups are evaluated and
  stored.
- A segment's `start` must lie inside its area, not before the end of
  the segments placed ahead of it, and be a multiple of its `align`.
  An optional segment no object has is still placed (size 0), so that
  task 7 can define its symbols.
- Fixup values are checked against the range of their kind, with the
  assembler's messages, at the operand's position in the source.
  `DIRECT` takes the low byte of any address from 0 to 65535; that the
  address is in the page DP holds is checked by `.setdp` assertions
  (milestone 3, task 11), and direct segments must lie within one page
  (task 9; see "Direct page segments").
- Errors without a source position (a segment missing from the config)
  name the object file.
- Each area with a file is written from its start address: to the end
  of its last segment, or its whole `size` with `fill = yes`. Areas that
  share a file are written one after another in `MEMORY` order. Nothing
  is written after an error.

How symbols are resolved (milestone 2, task 7; `src/ld69/link.c`):

- After placement, the linker defines the configuration's symbols, then
  every object's exports, in command-line order. A segment with
  `define = yes` gets `__NAME_LOAD__` and `__NAME_RUN__` (its address;
  they differ only once `run` exists) and `__NAME_SIZE__`, as in ld65.
  A name defined twice is an error at the second definition, with a
  note at the first.
- Every import must name a defined symbol ("'x' is imported, but
  nothing exports it", at the `.import`).
- An export's value is computed when a fixup (or another export) first
  needs it, so it may depend on imports: `back = start + 3` in one
  module, with `start` exported by another. An export that depends on
  itself is an error at its definition; an error in an export's value
  is reported once, there. Exports nothing uses were never computed
  until milestone 4, which computes every export on every link (see
  "Milestone 4 outputs").

### Command lines

- `ca69 [-o file.o] [--cpu CPU] [--feature NAME] [-I dir]... [-D
  name[=value]]... file.s`:
  the default output is the input name with its extension replaced by
  `.o`, as in ca65. `-I` has the long form `--include-dir`, as in ca65.
  Command-line tests write into the build tree. Milestone 4 adds
  `--bin-include-dir dir`, `-l file` (`--listing`), `--list-bytes n`,
  `--list-expansions` and `-g` (`--debug-info`); see "Milestone 4
  outputs".
- `ld69 -C config [-o file] file.o...`: `-o` names `%O` (default
  `a.out`, as in ld65). Milestone 4 adds `-m file` (`--mapfile`),
  `-vm` and `-Ln file`.
- `od69 file.o...`.
- No built-in targets (ld65's `-t`) for now.

### Listings and debug information

- `ca69` produces an **assembler listing** (source, addresses, bytes, macro
  expansions on request; see "Milestone 4 outputs").
- ld65-style full debug info (`--dbgfile`) is **deferred**, but the
  architecture must allow it:
  - every token, expression, fragment, and symbol carries a source position
    (file, line, column);
  - symbols are tracked with scopes from the start, even before
    `.proc`/`.scope` are implemented;
  - the object format is extensible (see above).

### Milestone 4 outputs

Decided in review of #32 (checked with ca65 2.19, ld65 2.19 and lwlink
4.23). Milestone 4 adds a `ca69` listing, `ld69` output formats in
ld65's `FILES` section (raw binary, S-records, Intel HEX), a map file,
a label file with the labels `ca69 -g` writes into objects, and
`--bin-include-dir`. It is done when output runs in an emulator of the
SB 6809 Mk2. Still later (milestone 9; see "Milestones 5, 6, 8 and 9"):
ld65's `--dbgfile`, line tables in objects, `ld69 -D`, an entry point
(`SYMBOLS`, and the address in `S9` records), and label-file formats
other than the generic one.

**`--bin-include-dir`.** As in ca65: `-I` directories are searched for
`.include` only, and `--bin-include-dir dir` (no short form) for
`.incbin` only (ca65 2.19 fails to `.incbin` a file in a `-I`
directory). The directories of the files being read are searched first
for both, as before.

**Listing** (`ca69 -l file`, `--listing`). ca65's layout:

```
ca65 V2.19 - Git 16258d812
Main file   : a.s
Current file: a.s

000000r 1  A9 01        start:  lda #1
000002r 1  AD rr rr             lda ext
00000Dr 1                       .include "inc.inc"
00000Dr 2  07                   .byte INCVAL
00000Er 1  xx xx xx xx          .res 300
000012r 1  xx xx xx xx
000016r 1  xx xx xx xx
00C000  1  EA           abs1:   nop
```

- A header (`ca69 VERSION`, the main file's name and the current
  one's, as ca65 writes them), then one line per source line read:
  address, `r` if it is relocatable (not in an `.org` region), the
  include depth (1 for the main file), up to 4 bytes, and the line's
  text as written (tabs kept).
- Addresses have 4 hex digits, not ca65's 6, and the include depth's
  column is 2 characters wider (`0000r 1    86 01        start:`), so
  the line's text still starts in column 25, as in ca65, and tabs in it
  line up as in the source. A line without text (an empty line, or one
  continuing a statement's bytes) ends after its last column, without
  ca65's trailing blanks.
- Bytes the linker fills in are `rr`, uninitialized bytes `xx`. A
  statement with more than 4 bytes continues on lines with only an
  address and bytes, up to `--list-bytes n` bytes (default 12; 4 to
  255, or 0 for no limit), which `.listbytes n` (or `unlimited`)
  changes from where it appears. Bytes past the limit aren't shown. As
  in ca65, `.listbytes` takes 4 to 255 or `unlimited` (not 0), and is
  checked without `-l` too.
- Every line read is listed: lines in false conditionals, macro
  definitions, `.include` lines (followed by the included file's
  lines).
- `.list on|off|+|-` adjusts a counter, as in ca65: `-l` starts it at
  1, `on` adds 1, `off` subtracts 1 (below 0 is an error, ca65's
  "Counter underflow"), and lines are listed while it is above 0. The
  `.list` line that turns listing off is listed, and so is the one
  that turns it back on. As in ca65, `.list` alone means `.list on`,
  and without `-l` the argument is checked but the counter isn't (no
  error for more `off`s than `on`s).
- The listing is written only if assembly succeeds (as ca65's), along
  with the object file. Pages (`.pagelength`, `--pagelength`) came in
  milestone 6, task 4. Unlike ca65, no line is listed for the end of
  the file (ca65 lists an empty one with the final address).

**Macro expansions in the listing.** Both ca65's style and lwasm's,
because listing every expansion can make a listing very large:

- By default, as ca65: the call line shows the expansion's bytes (up to
  the `--list-bytes` limit, continued on further lines as for any
  statement), and the expansion's lines aren't listed.
- With `--list-expansions` (ca69's own; ca65 has no such option), as
  lwasm: the call line has no bytes, and the expansion's lines follow
  it, each with its address and bytes, the body's text as written in
  the `.macro` (parameters not substituted; the bytes show the values),
  and `+` after the depth for each level of expansion (`1+`, `1++`). A
  nested call is listed the same way inside the expansion it is in.
- `.list off` in a macro body hides the lines read after it. By
  default, as in ca65 2.19 (checked while implementing task 1; the
  plan first said otherwise), the call line still shows all of the
  expansion's bytes, and the lines after the call are hidden until a
  `.list on`. With `--list-expansions`, the expansion's lines after it
  are hidden too. `.list on` in a macro body shows the line it is
  listed with: the call line by default, as in ca65.

**Output formats.** ld65's `FILES` section gives each output file a
format:

```
FILES {
    %O: format = ihex;
    "rom.bin": format = bin;
}
```

- Formats `bin` (or `binary`, as in ld65; the default), `srec` and
  `ihex`. ld65 has `o65` and `atari` and no hex formats, so `srec` and
  `ihex` are ld69's own names (lwlink's `-f` values).
- As in ld65, a file in `FILES` must be one that `MEMORY` names (`%O`
  or a string), and a file's format may be given once (in one entry,
  or in two for the same file). An entry may have no attributes, and
  may name `""` if a memory area does (a file that isn't written). Unlike ld65,
  `FILES` may come before `MEMORY`, as other sections may.
- No command-line format option (lwlink's `-f`), as in ld65.

**What an S-record or Intel HEX file holds.** Only initialized bytes,
at their load addresses: each segment's bytes, but not the gaps between
segments, uninitialized space (`.res` and `.align` without a fill
value), `fill = yes` padding, or `bss` segments. `.res n, value` is
initialized. A program loaded into RAM through a monitor then changes
only the memory it defines (lwlink, similarly, leaves out `bss`
sections). For an EEPROM programmer, the raw image (`fill = yes`) is
the file to use, as `tests/link/mk2/mk2.bin` is; hex files get no
address offset (what the ROM's own `Makefile` uses `srec_cat` for).

**Records.**

- At most 16 data bytes a record (as lwlink and lwasm), starting a
  new record where initialized bytes resume after a gap.
- S-records: `S1` data records and an `S9` end record with address 0.
  No `S0` header or `S5` count, as lwlink: a simple monitor's loader
  may handle only `S1` and `S9`.
- Intel HEX: type 00 data records and the end record `:00000001FF`; no
  extended address (types 02 and 04) or start address (03 and 05)
  records, which 16-bit addresses don't need. The Mk2 monitor's loader
  rejects every type but 00 and 01.
- Lines end with CR LF on every platform, as lwlink and lwasm write
  them: the Mk2 monitor ends a line only on CR. The listing, map and
  label files end lines with LF on every platform, so their tests
  compare the same bytes everywhere.
- No entry point (lwlink's `-e`, which it writes in the `S9` record
  and, not as the standard has it, in its Intel HEX end record): it
  belongs with `SYMBOLS` in milestone 9, which writes it in `S9` and
  an Intel HEX type 05 record ("Milestones 5, 6, 8 and 9").

**Map file** (`ld69 -m file`, `--mapfile`; `-vm` for a verbose one).
ld65's layout:

```
Modules list:
-------------
a.o:
    CODE              Offs=000000  Size=000157  Align=00001  Fill=0000
...
Segment list:
-------------
Name                   Start     End    Size  Align
----------------------------------------------------
CODE                  008000  00815A  00015B  00001
...
Exports list by name:
---------------------
ext                       008157 RLA    start                     008000 RLA

Exports list by value:
...
Imports list:
-------------
ext (m.o):
    a.o                       a.s:1
```

- Each object's pieces of segments (offset in the segment, size,
  alignment, padding before it); every segment (start, end, size,
  alignment); exports by name and by value, two to a line, with flags;
  and each import with the objects and positions that import it.
- Addresses and sizes with 4 hex digits rather than 6 (sizes that
  reach $10000 with 5), alignment as ld65.
- Flags: `R` if something imports it, `L` for a label or `E` for a
  constant, and the address size: `A` absolute or `D` direct (ld65's
  `Z`). Objects record which exports are labels: a flag in the exports
  section (format changed in place, still 1.0).
- As in ld65, `-m` lists only exports that something imports, and
  segments and pieces that aren't empty; `-vm` lists all of them,
  including the linker's symbols (`__CODE_LOAD__`, shown as from
  `[linker generated]`). As in ld65, `-vm` without `-m` does nothing.
- Details settled in task 3 (checked against ld65 2.19):
  - The segment list is in address order (segments at one address in
    the configuration's order), with the columns' headings over the
    4-digit columns (`Name                 Start   End  Size  Align`).
    A segment's alignment is its own or its largest piece's, whichever
    is larger; an empty one's end is its start.
  - A constant outside $0000-$FFFF is shown with all its digits, as
    ld65 shows them (`FFFFFFFF` for -1, `12345`), so its line is wider.
  - The exports lists are sorted by name (byte order, as `strcmp`) and
    by value (unsigned, then by name).
  - Blank lines between the lists as ld65's (two after the modules and
    segments, three after each exports list, one at the end), but no
    trailing blanks on any line.
  - The map is written only when the link succeeds, after the output
    files.

**Every export computed.** ld65 computes exports nothing uses only
when it writes a map or label file, so `bad = 5 / zero` fails the link
only with `-m` or `-Ln`. `ld69` computes every export on every link,
so asking for a map file can't change whether a link succeeds. Each
error is still reported once, at the export.

**Label file** (`ld69 -Ln file`). A generic format first, since it is
easily converted to any other: one symbol a line, `NAME=VALUE`, no
spaces, the value as `0x` and 4 uppercase hex digits (`start=0x8000`):

- every export (including constants and the linker's symbols), then
  every label from objects assembled with `-g`, each in the order of
  the objects on the command line and of the symbols in each;
- labels only, not `=` constants that aren't exported (as ld65), and not
  unnamed labels; cheap locals as `@name` (the same name may appear
  more than once, at different addresses, as in ld65's file);
- an exported label once (ld65 lists it twice, from the export and from
  the debug information).
- Settled in task 4 (checked with ld65 2.19): a macro's `.local` labels
  are listed, as ld65 lists them with its generated names
  (`LOCAL-MACRO_SYMBOL-0001`), under ca69's generated names (`lp#1` for
  `lp` in the first expansion). A constant outside $0000-$FFFF is written
  with all its digits (`0x12345`, `0xFFFFFFFF` for -1). The file is
  written only when the link succeeds, after the map file; the order is
  the configuration's symbols, then each object's exports, then each
  object's labels, in the order their names first appear in its source.

`-Ln` keeps ld65's option name, though ld65's file is VICE's format; a
later option (such as `--label-format vice`) chooses other formats.
The published xroar-dev (bluearcus/xroar-dev) reads symbols in a record
format of its own (`tools/gensym.py`); the generic file can be
converted to it.

**Labels in objects.** `ca69 -g` (`--debug-info`, as in ca65) writes a
new labels section (id 7): each label that isn't exported, with its
name, expression (segment + offset, or a constant in an `.org` region)
and position. Without `-g`, or with no such labels, objects are as
before: the section is absent. `od69` prints labels after the
assertions (`label @loop = (+ [CODE] 3)`). ld65 needs `ca65 -g`
for labels in its label file too. Line tables (ca65's `-g` writes them
too) wait for `--dbgfile`. (Milestone 9, task 4 replaced the labels
section with a symbols section, id 7, that has every symbol: "Debug
information in objects as built".)

**Loading in an emulator.** The milestone's "output loads" is shown in
**usim** (Ray Bellis, github.com/raybellis/usim; C++20, MPL-2.0), used
unless it turns out to have a blocker. usim is a library of emulated
chips that a short C++ program wires into a machine: a 6809, and an
MC6850 ACIA that interrupts on receive when its control register
enables it, as the Mk2's ROM does (`$95`), with a console on the
terminal (stdin and stdout, raw mode). Its example machine
(`main09.cpp`: RAM at $0000, ROM at $E000, the ACIA at $C000 on FIRQ)
loads its ROM from an Intel HEX file. The Mk2 differs in a few lines:
ROM from $8000, and the ACIA at $80F0 (in the I/O page at the start of
the ROM's space, which the ACIA takes over), on FIRQ as in usim's
example (the ROM's vectors put the ACIA's handler at $FFF6, the FIRQ
vector; an earlier draft of this plan said IRQ).

Others considered: XRoar and xroar-dev emulate Dragons and CoCos only,
where the Mk2's ROM can't run; gorsat/6809's ACIA ignores its control
register and never interrupts, so the interrupt-driven ROM can't run;
MAME would need a Mk2 driver and a build from source.

The test (milestone 4, task 5):

- `tools/mk2emu/`: the Mk2 machine for usim (`mk2.cpp`, built against
  a usim checkout next to this repository, like lwtools; a README says
  how), and a script that runs it. Like `tools/golden.py`, a developer
  tool: the build and the regular tests never need it.
- A small program for the Mk2's RAM in `tests/link/mk2/` (`hello.s`,
  at $1000), which prints a message through the ROM's `cputs` (at its
  address in the ROM's map file) and returns, linked as Intel HEX and
  compared byte for byte with an expected file like the other link
  tests (`ld69_link_mk2_hello`).
- The script (`tools/mk2emu/check.py`) assembles and links the ROM and
  the program with the `ca69` and `ld69` of a build tree, starts the
  emulator with the ROM as `ld69` wrote it in Intel HEX (usim's own
  reader loads it), types the monitor's `H` command and the program's
  Intel HEX, then the `K` command (call; not `J`, so that the monitor's
  prompt coming back shows the program returned), and checks that the
  monitor took every record, the message is printed and the prompt
  comes back.
- Settled in task 5: the monitor's `H` command couldn't read standard
  records (it had never been used: the monitor was ported from a 6502
  version). `ihex_load`'s `@read_byte` wanted a digit count of exactly
  2, but `hex2bin` counts the whole run of digits (which `address_arg`
  relies on), so every record was a syntax error; and `ldb
  INPUT_BUF_SIZE` loaded the byte at $50 rather than the constant. At
  the user's request both are fixed, without changing any size, in the
  port and in the original sources the reference `mk2.bin` is rebuilt
  from with lwtools (`tests/link/mk2/README.md`, "Fixes to the
  original"). `mk2emu -l` (load a program into RAM with a strict reader)
  was the first way in, and stays as an option.
- The Mk2 ROM is also linked as S-records and as Intel HEX and
  compared with expected files in `tests/link/mk2/` (milestone 4, task
  2). Before they are committed, each is converted back to a binary
  with `srec_cat` (SRecord, another developer tool) and compared with
  `mk2.bin`.
- Optionally, the same program and ROM on the user's SB 6809 Mk2.

Checked in task 5: usim builds on macOS with clang 21 (`-Werror`
clean), given working Command Line Tools (a stale
`CommandLineTools/usr/include/c++/v1` hides the SDK's libc++ headers;
`tools/mk2emu/README.md` has the workaround). usim gives each access to
the first device attached at the address, so the ACIA is attached
before the ROM. A run doesn't rely on usim's console (which reads $FF
forever at the end of input, and quits on `~.` only after a newline):
with `-i`, the machine types a file's bytes into the ACIA, starting at
the monitor's first prompt (the ROM resets the ACIA as it starts, which
would lose a character received earlier), and halts a set number of
cycles after the input is used up.

### Milestones 5, 6, 8 and 9

Decided in review of #41 (checked with ca65 2.19, ld65 2.19, ar65 2.19
and SRecord 1.65). The "Later" row of milestone 4's table was too big
for one milestone (some 15 tasks; milestone 4 was 5), so it is split by
kind of work into four, in this order: the assembler's language first,
since most ca65 programs lean on it (5: scopes and data structures; 6:
text and tokens), then libraries, then the linker's rarer features and
debug information. Those last two were planned as milestones 7 and 8;
when `tr69` was put ahead of them as milestone 7, they became 8 and 9.
See "Milestones" for each one's scope.

**ca65's directives.** An inventory against ca65 2.19's 167 directive
and function names:

- Already in ca69: data directives, segments, imports and exports,
  `.org`/`.reloc`, `.res`/`.align`, `.include`/`.incbin`,
  conditionals, macros, `.assert`, `.list`/`.listbytes`, `.setcpu`,
  `.feature`, the expression functions so far.
- Milestone 5, scopes and symbols: `.proc`/`.endproc`,
  `.scope`/`.endscope`, `a::b` and `::name`, `.sizeof`, `.set`,
  `.referenced` (`.ref`), `.ifref`, `.ifnref`, and `.referto`
  (`.refto`), which this inventory missed (added to task 4 by the
  user's decision).
- Milestone 5, data structures: `.struct`/`.endstruct`,
  `.union`/`.endunion`, `.enum`/`.endenum`, `.tag`.
- Milestone 5, segment and CPU shortcuts: `.code`, `.rodata`, `.data`,
  `.bss`, `.pushseg`/`.popseg`, `.pushcpu`/`.popcpu`.
- Milestone 6, text and tokens: `.repeat`/`.endrepeat`,
  `.define`/`.undefine`, `.definedmacro`, `.delmacro`, `.concat`,
  `.left`, `.mid`, `.right`, `.string`, `.ident`, `.sprintf`, `.strat`,
  `.tcount`, `.match`, `.xmatch`, `.ismnemonic`, `.charmap`,
  `.pushcharmap`/`.popcharmap`, `.literal`, `.linecont`, `.localchar`,
  `.case`, `.fatal`, `.end`, `.time`, `.version`; and `.addrsize`,
  `.debuginfo` and `.pagelength`, which this inventory missed (added
  when milestone 6 was planned, by the user's decision). Also ca65's
  `.feature`s that change only how text is read (decided then):
  `string_escapes`, `c_comments`, `underline_in_numbers`,
  `loose_string_term`, `loose_char_term`, `missing_char_term`,
  `at_in_identifiers`, `dollar_in_identifiers`,
  `leading_dot_in_identifiers`, `line_continuations` (`.linecont`), and
  `addrsize` (accepted and ignored, as in ca65 2.19, where `.addrsize`
  works without it).
- Linking: `.forceimport` (milestone 8), `.dbg` (with `--dbgfile`,
  milestone 9).
- Not implemented: the 6502-only `.a16`/`.a8`, `.i16`/`.i8`, `.asize`,
  `.isize`, `.smart`, the `.p02`-style CPU selectors and their
  `.ifp02`-style conditionals, `.bank`, `.bankbytes`, `.faraddr`,
  `.forceword`, `.macpack` (its packages are 6502 macros), and the `zp`
  spellings (`.exportzp`, `.importzp`, `.globalzp`, `.zeropage`;
  decided earlier: 6809 names only, "Direct page segments"). ca65's
  `.cpu` (one bit per 6502 instruction set) means nothing here;
  `.ismnemonic` (`.ismnemonic(ldq)` true on the 6309) covers the usual
  need, and `.pushcpu`/`.popcpu` save and restore `.setcpu`'s CPU.
  `.fileopt` (comments in the object file, which nothing reads) and
  `.autoimport` (imports every undefined name; error-prone) are left
  out. So are `.condes`, `.constructor`, `.destructor` and
  `.interruptor`, with ld65's `CONDES` feature (tables of routines the
  linker gathers, which cc65's C runtime uses), unless a use appears.
  Of ca65's `.feature`s, the 6502-only `bracket_as_indirect` and
  `long_jsr_jmp_rts` are left out, and so (decided when milestone 6 was
  planned) are those that change statements rather than text:
  `labels_without_colons`, `dollar_is_pc`, `pc_assignment`,
  `ubiquitous_idents` and `force_range`. They mostly serve sources
  written for other assemblers, which the planned translator (below)
  is for. ca65's `.null` names a token that no directive uses.

**When a milestone is done; tests compared with ca65.** ca65 assembles
only 6502 code, but data directives, symbols, structures, `.repeat`,
`.define`, string functions and `.charmap` don't depend on the CPU: a
source that uses only those assembles to the same bytes with ca65 and
ca69. So milestones 5 and 6 are done when each feature gives the symbol
values and bytes ca65 2.19 gives, shown by comparison tests, plus unit
tests for the 6809 sides (operands using scoped names, `.sizeof` of
code). The comparison tests work like the golden files for lwasm:
CPU-independent sources in `tests/ca65/`, with the bytes ca65 and ld65
make from each committed beside it by a developer tool
(`tools/ca65ref.py`, which needs cc65, as `tools/golden.py` needs
lwasm), checked by ctest without cc65.

Found in milestone 5, task 1: not every data directive gives the same
bytes. ca65's `.word`, `.addr` and `.dword` are little-endian, as the
6502 reads them, and ca69's big-endian (decided in milestone 3), so the
comparison sources write wider values with `.dbyt`, big-endian in both
(32-bit ones as `.dbyt .hiword(v), .loword(v)`). They also avoid `<`,
`>` and `^` as byte operators (size forcing in ca69) and negative
`.byte` and `.dbyt` values (ca65 rejects them; ca69 takes -128 and
-32768 up). `tests/ca65/README.md` lists the rules. Each test is one
source, `NAME.s`, linked with `ca65.cfg` or its own `NAME.cfg` (both
linkers read it), its image `NAME.bin`; anything ca65 or ld65 prints
fails `tools/ca65ref.py`, so the images come from clean builds.

**Scopes, structures and the rest of milestone 5,** as ca65 2.19 does
them (checked):

- `.proc pr` starts a new scope for cheap locals: `bne @c` inside it
  goes to the proc's own `@c`, not one before it. Names not defined in
  the proc are found in the scopes around it (`jmp start`), and
  `pr::inner` reaches into it from outside.
- `.export x` at file scope doesn't see a label `x` inside a `.proc`
  ("never defined"); inside the proc, it exports the proc's `x` under
  the plain name `x`.
- `.sizeof(pr)` is the proc's size in bytes (8 for 8 bytes of code).
- `.struct pt` with `.word`, `.byte` and a union of `.byte`/`.word`:
  `.sizeof(pt)` 5, `pt::yy` 2, both union members at 3. `.enum col`
  with `red`, `green = 5`, `blue`: `col::blue` 6; an anonymous `.enum`
  defines its names in the current scope. `p1: .tag pt` reserves 5
  uninitialized bytes, and `.sizeof(p1)` is 5.
- `.set` is written `name .set value`.

**Scopes as built (milestone 5, task 2).** Checked further with ca65
2.19 and its source (`symtab.c`, `symbol.c`, `expr.c`):

- **Finding a name in the scopes around (decided in task 2).** ca65
  binds every name used in a scope to that scope, and only at the end
  of assembly looks in the scopes around for one still undefined. So in
  ca65, with `outer = 2` at file scope, `.if outer = 2` or `.res outer`
  inside a `.proc` is "Constant expression expected", and in `shadow =
  9` / `.proc pr` / `.byte shadow` / `shadow = 4` the `.byte` is 4.
  ca69 instead looks outwards at once: a name already defined (or
  imported) in a scope around is that symbol straight away, so `.if
  outer` works. To keep ca69 from giving other bytes than ca65 where
  they differ, the name is kept as an alias in each scope from the
  current one out to that one, and defining it in one of them
  afterwards is an error ("'shadow' can't be defined in this scope
  after a use of '::shadow' from a scope around it"). A name not
  defined anywhere yet is resolved at the end of the input, as in ca65.
  One difference remains: in ca65, using `outer` in a proc makes a
  later `.defined(outer)` (or `.ifdef outer`) there 0, since the use
  made an undefined `pr::outer`; in ca69 it stays 1. That is a side
  effect of ca65's lookup that isn't worth copying.
- **`.sizeof` of a scope (decided in task 2).** ca65 evaluates it on
  the spot, so it is an error before the scope is closed and for a
  scope that put no bytes in its opening segment. In ca69 it is a value
  that layout fills in (sizes of relaxed instructions are known only
  then anyway): allowed inside the scope and after it, 0 for an empty
  scope. The scope must have been opened (ca65's "No such scope" for a
  name used before its scope, as for `a::b`). The size is the bytes put
  into the segment that was current when the scope was opened, from its
  start to its end, as ca65's. `.sizeof` of a label (in ca65, the size
  of its line) comes with `.tag` in task 3.
- As ca65: `.proc pr` defines the label `pr` and opens the scope `pr`
  (scopes and symbols are named apart: a symbol and a scope can share
  a name); `.scope` may be anonymous; a scope can't be opened twice
  ("Duplicate scope"); a cheap-local scope starts at `.proc` (its label)
  and at the end of any scope (ca65 defines a size symbol there), not
  at `.scope`; `a::b` names a scope found from the current one
  outwards, then the scopes inside it, and must come after the scope is
  opened; `::b` is the file's; names can be defined in another scope
  (`sc::late = 1`, `::gl = 2`). Unnamed labels don't depend on scopes.
- Exports and imports: `.export` and `.global` name the current scope's
  symbol, and an export of a name the scope doesn't define exports the
  one around it (as ca65). `.import` defines the name in the current
  scope. Objects name exports and imports without their scopes, so two
  scopes exporting the same name is an error at assembly (ca65 writes
  both, and ld65 reports a duplicate), as is importing a name another
  scope exports; the same name imported in two scopes is one import.
- Names in messages, and in `-g` labels and the label file, have their
  scopes (`pr::inner`, `pr::@c`; anonymous scopes left out). Listings
  show the source as written, so they need nothing for scopes.
- Fixed along the way: hidden labels (the one `*` makes, and now those
  at the start and end of a scope) were written to `-g` labels as `*`.

**Structures as built (milestone 5, task 3).** Checked with ca65 2.19
and its source (`struct.c`, `enum.c`, `pseudo.c` `DoTag`, `expr.c`
`FuncSizeOf`, `main.c`); `tests/ca65/structs.s` compares the bytes.
In `src/ca69/structs.c`:

- As ca65: a named `.struct`, `.union` or `.enum` opens a scope (scope
  kinds `SCOPE_STRUCT`, `SCOPE_ENUM`) for its members; an anonymous one
  defines them in the current scope. A structure member is
  `[name] storage [count]`: `.byte`/`.byt` 1, `.dbyt`/`.word`/`.addr` 2,
  `.dword` 4, `.res n`, `.tag name` (the structure must be ended), or a
  nested `.struct`/`.union`; the count (no comma, unlike `.tag`
  outside) must be at least 1, and a member at most $FFFFFF bytes. A
  member is a constant (its offset) with a size. An anonymous nested
  structure continues the offsets around it; a named one is a structure
  of its own whose offsets start at 0, though its size counts in the
  one around it, and a member can name it (`m .union`). `.org n` sets
  the next member's offset without changing the size. A name before
  the storage is a member's even if it is a mnemonic. Members are
  constants, so they aren't `-g` labels.
- Enum members are `name [= value]`: the value given (any expression,
  even one the linker works out), or 1 more than the member before.
  An enum has no size (`.sizeof` of one is an error, as in ca65).
- Lines inside are read by `struct_line` from the statement loop while
  `Asm.frames` isn't empty, so conditionals and macro calls work there
  (a false `.if` skips members, as ca65); any other directive is an
  error. A wrong end (`.endunion` for a `.struct`) is an error, but
  ends it anyway, so that what follows isn't read as members. Defining
  a member starts a cheap-local scope, as does the end of a named
  structure (ca65 defines its size symbol there), but not an empty or
  anonymous enum or an anonymous structure.
- `.tag name[, count]` outside a structure reserves its size,
  uninitialized (at most 65536 bytes, as `.res`).
- `.sizeof(name)`: a scope of that name if there is one, and otherwise
  a symbol, as ca65 looks (from the current scope outwards for a plain
  name). Each label has a size (`Symbol.size_sym`, a hidden constant):
  the bytes its line puts into its segment, set at the end of its line
  (`label_size` in `asm.c`). It is known then unless the line has a
  fragment whose length layout works out (a relaxed instruction, or
  `.align` after one), when it is the difference of the label and one
  at the end of the line. A `.proc`'s label has the proc's size. Cheap
  locals have sizes too.
- **Differences from ca65 (decided in task 3).** A label on a line that
  switches regions (`.org`, `.reloc`) has size 0; ca65 subtracts
  addresses across the regions (a range error in its probe). As for
  scopes, a size that layout works out can be used before layout; ca65
  knows every size when the line is read. Otherwise as ca65: `.sizeof`
  of a label on its own line, or of one not defined yet, is an error;
  so is that of a symbol that isn't a label or member. Sizes are 0 for
  a line that switches segments or calls a macro (whose lines come
  after it), as in ca65.

**Symbols and shortcuts as built (milestone 5, task 4).** Checked with
ca65 2.19 and its source (`main.c` for `.set`, `symentry.c` `SymDef`
and `SymRef`, `condasm.c`, `pseudo.c`); `tests/ca65/variables.s` and
`segstack.s` compare the bytes.

- **`.set`**, as ca65: `name .set value`, for a plain name, a cheap
  local or a name with scopes; the value must be a constant known on its
  line. Each use of a variable has its value at that point, and a use
  before the first `.set` has the first value. In ca69 each `.set` after
  the first makes a new symbol of that name in that scope
  (`symtab_define_var`), which lookups find from then on, so expressions
  keep the symbol they were given; an alias to a variable (a use from a
  scope inside) follows to the latest one. A variable can't be defined
  with `=` or as a label, nor a symbol so defined with `.set`; it can't
  be exported or declared global (all errors in ca65 too). Each `.set`
  starts a cheap-local scope, as every definition does in ca65.
- **References**, as ca65's `SF_REFERENCED`: a symbol is referenced
  once an assembled line uses it in an expression (`.assert` included),
  names it in `.referto`/`.refto`, or exports it (`.export`, not
  `.global` or `.import`). `.defined`, `.ifdef`, `.sizeof` and the tests
  themselves don't count. `.referenced(name)` (`.ref`), `.ifref` and
  `.ifnref` look the name up as `.defined` does, without making a
  symbol. `.referto` of a name never defined is an error at the end, as
  in ca65. A variable stays referenced when `.set` changes it.
- **Differences from ca65 (decided in task 4), both from task 2's
  lookup.** A use inside a scope of a name already defined around it
  references that symbol, so `.referenced(outer)` after `.proc pr` /
  `lda #outer` is 1; in ca65 the use makes an undefined `pr::outer`,
  and `::outer` isn't referenced (0). And `v .set` in a scope after a
  use there of a `v` from around it is an error, as for any definition;
  ca65 makes a new `pr::v`, which the earlier use then refers to.
- **Segments**: `.code`, `.rodata`, `.data` and `.bss` are `.segment`
  with that name and no address size, so a segment used before keeps
  its own (`.segment "BSS": direct` then `.bss` is direct).
  `.pushseg`/`.popseg` save and restore the current segment, at most 16
  deep, as ca65; since `.org` is per segment, the segment comes back in
  the region it was in. `.pushcpu`/`.popcpu` save and restore the CPU
  `.setcpu` selected, at most 8 deep. Popping an empty stack and
  pushing a full one are errors. Stacks not empty at the end of the
  input get a warning, as in ca65, but at the latest push left (ca65's
  has no position), one for each stack.

**Text and tokens (milestone 6).** Checked with ca65 2.19, its manual
and its source (`repeat.c`, `macro.c`, `nexttok.c`, `scanner.c`,
`pseudo.c`, `expr.c`, `feature.c`, `listing.c`,
`common/tgttrans.c`). As ca65, except where marked as decided.

- **Where each works.** ca65 handles these at three levels, and ca69
  does the same:
  - `.define` names are replaced as tokens are read (in ca65's
    scanner), so everywhere. That includes skipped lines, and bodies
    being stored by `.macro`, `.define` and `.repeat`: a body stores a
    define's tokens as they are then, so `.byte ONE` in a macro still
    gives 1 after `.undefine ONE` / `.define ONE 7`. Only the name after
    `.define` and `.undefine` isn't replaced. In ca69 this is a layer
    between the input stack and the token reader. The reader's lookahead
    must not read the name after `.define` before replacement is turned
    off.
  - The token functions `.concat`, `.left`, `.mid`, `.right`,
    `.string`, `.ident` and `.sprintf` run when the parser reaches them
    (ca65's `NextTok`). They don't run while a body is stored or a line
    is skipped. Some take constant expressions, parsed on the spot
    (`.left(.tcount(x)-1, x)`), so in ca69 they run in `asm_advance`,
    above the token reader. Their results go back into the input as a
    short expansion.
  - The rest are expression functions (`.strat`, `.tcount`, `.match`,
    `.xmatch`, `.ismnemonic`, `.definedmacro`, `.addrsize`, `.time`,
    `.version`) or directives.
- **`.repeat count[, name]` ... `.endrepeat` (`.endrep`).**
  - The count must be a constant known on its line, and at least 0.
  - The body is stored like a macro's, nested `.repeat`s included, and
    replayed `count` times. Each identifier `name` in it is replaced by
    the number of the pass, from 0. Only identifiers are replaced:
    `.strlen("i")` stays as it is.
  - Nested repeats work: `.repeat 2, i` / `.repeat 2, j` /
    `.byte i*16+j` gives 00 01 10 11. An inner repeat or a label named
    like an outer counter is an error, because the name has already
    been replaced by a number.
  - A count of 0, or an empty body, does nothing.
  - A repeat's bytes are listed on the `.repeat` line, as a macro
    call's are.
- **`.exitmacro` in a `.repeat` (decided).** Inside a macro, it ends
  the macro's expansion and the repeats inside it at once, as the
  manual says ("abort a macro expansion immediately"). ca65 2.19 runs
  the remaining repeats to the end, and skips only the macro's lines
  after them. With `.repeat n, q` / `.if q = 1` / `.exitmacro` /
  `.endif` / `.byte $50+q`, `m 3` gives 50 51 52 in ca65 and 50 in
  ca69. Outside a macro, `.exitmacro` is an error, even in a `.repeat`.
- **`.define name[(params)] tokens`.**
  - The body is the rest of the line. A `(` straight after the name
    always starts the parameter list, so `.define SP (9)` is an error.
  - A call takes its arguments **without** parentheses, as the manual
    says. They are separated by commas, and the last one runs to the
    end of the line. Each may be wrapped in `{}`, which isn't kept and
    ends it. There must be as many arguments as parameters ("Macro
    parameter #2 is empty").
  - So with `.define TWICE(v) (v*2)`: `TWICE 3` is 6; `TWICE(3)+1` is 5,
    because the argument is `(3)+1`, giving `((3)+1*2)`; and
    `TWICE {3}+1` is 7.
  - A define that uses its own name is an error ("Cannot expand an
    incomplete macro").
  - Names are case-sensitive and share the namespace with `.macro`
    ("A macro named 'mm' is already defined").
  - Replacement works on tokens, so even `.define EQU =` works.
  - `.undefine` (`.undef`) removes a define.
- **`.definedmacro(name)` and `.delmacro`.** `.definedmacro` is 1 for a
  `.macro` name. A define's name is replaced before the function sees
  it. `.delmacro name` (`.delmac`) deletes a `.macro`. It is an error
  for a define, and during the macro's own expansion ("Cannot delete a
  macro that is currently expanded").
- **Token functions.**
  - `.concat("ab", "cd", "")` makes one string.
  - `.left(n, tokens)`, `.right(n, tokens)` and `.mid(start, n,
    tokens)` take tokens, optionally in `{}`, so that they can include
    commas: `.left(3, {1, 2, 3})` is `1 , 2`. Negative counts are taken
    as 0. A `.mid` start outside 0 to 100 is silently taken as 0.
  - `.string(x)` turns into a string: a name, with its scopes as
    written (`::sc::nm`); a cheap local, with its `@`; or a constant
    expression, in decimal.
  - `.ident("lab")` turns a string into a name (or a cheap local). It
    is an error if the string isn't a valid name.
  - `.sprintf(format, ...)` takes `%%`, the flags `-+ #0`, a width and
    a precision in digits, and the conversions `d i o u x X` (constant
    expressions), `s` (strings) and `c` (1 to 255).
  - **`.sprintf`'s formatting (decided): C's rules, on 32-bit values.**
    ca65 2.19 formats with its own printf, which differs from C: it
    pads `%5s` and `%3c` on the wrong side (`ab   ` for `%5s`, `   ab`
    for `%-5s`), takes `%x` as signed (`-1` for -1), and gives `%X`,
    `%u` and `%o` of a negative value as 64 bits (`%u` of -1 is
    18446744073709551615). ca69 does as C's printf does with ca69's
    32-bit values: `   ab`, `ab   `, `ffffffff`, 4294967295.
  - **A define's arguments (decided: a known difference).** ca65 runs
    the token functions while it reads a `.define`'s arguments, so with
    two parameters, `SUM .concat("a", "b"), 3` passes `"ab"` and 3.
    ca69 reads a define's arguments below the layer where the functions
    run, so they are passed unrun, and that argument ends at the comma
    inside `.concat`'s parentheses (an error). In braces it works as in
    ca65: `SUM {.concat("a", "b")}, 3`. One-parameter defines, and
    arguments without commas, give the same results as ca65.
- **Expression functions.**
  - `.strat("hello", 1)` is `'e'`, put through the character map. An
    index outside the string is a range error.
  - `.tcount(tokens)` counts the tokens. Braces around them aren't
    counted, and `.tcount()` is 0.
  - `.match(a, b)` is 1 when the two lists have the same kinds of token
    (`.match(1 2, 3 4)` is 1, an identifier and a string 0). `.xmatch`
    also compares their values. Each directive and function is its own
    kind of token, as in ca65 (`.match(.byte, .res)` is 0), with ca65's
    aliases the same (`.xmatch(.def, .defined)` is 1); an operator's
    spellings are the same token (`.xmatch(.and, &&)` is 1). Names are
    compared with their case.
  - `.ismnemonic(name)` (`.ismnem`) is 1 for an instruction of the
    current CPU, so `.ismnemonic(ldq)` is 1 only on the 6309.
- **Character maps.**
  - `.charmap index, code`: both are constants from 0 to 255. The map
    starts as the identity.
  - These are put through the map:
    - strings in `.byte` and `.asciiz`;
    - `.strat`'s result;
    - every character constant in an expression, wherever it is:
      `'A'`, `.dbyt 'A'`, `.if 'A' = $C1`, and `.charmap`'s own index.
      So after `.charmap 'A', $C1`, `.charmap 'A', $11` maps $C1.
  - These aren't:
    - strings in `.literal` (its character constants are expressions,
      so they are);
    - strings in `.out`, `.error` and the token functions. A string
      `.sprintf` makes is translated when `.byte` uses it.
  - `.pushcharmap`/`.popcharmap` save and restore the map, at most 16
    deep. A stack not empty at the end gets a warning, as the segment
    and CPU stacks do.
- **How text is read.**
  - `.linecont +|-` is the same as `.feature line_continuations`: a
    backslash at the end of a line, outside a comment, joins the next
    line to it.
  - `.localchar '@'|'?'` sets the character that starts cheap locals
    (`?loc`).
  - `.case -` (and ca65's `-i`, `--ignore-case`) makes names
    case-insensitive. ca65 does this by upper-casing them, so they are
    upper-case in objects, maps and label files too (`.export lowup`
    exports `LOWUP`). `.case +` switches back.
  - The text features (`--feature` sets each from the start):
    - `string_escapes`: `\\ \' \" \t \r \n \xNN` in strings, put
      through the map like other characters.
    - `c_comments`: `/* ... */`, not nested.
    - `underline_in_numbers`: `$FF_FF`.
    - `loose_string_term`: strings in `'`. `loose_char_term`: character
      constants in `"`.
    - `missing_char_term`: `'a` without its closing quote. It doesn't
      work together with `loose_string_term`.
    - `at_in_identifiers` and `dollar_in_identifiers`: `@` or `$` in a
      name, but not first.
    - `leading_dot_in_identifiers`: `.name` is a name when it isn't a
      directive.
- **Small directives.**
  - `.fatal "message"` is an error, and assembly stops.
  - `.end` ends the input: nothing after it is read, not even the rest
    of the files that included this one. In a macro expansion, ca65
    2.19 fails an internal check; ca69 ends there as anywhere else.
  - `.time` is the time of assembly, in seconds since 1970.
  - `.version` (decided) is ca69's own version, by ca65's formula of
    major × $100 + minor: $0001 for 0.1. ca65 2.19 gives $0213.
  - `.addrsize(name)` is 1 for a direct symbol, 2 for an absolute one,
    and 0 if the size isn't known. As in ca65, a name not seen before
    is an error, and one only referenced so far is 0 with a warning
    (see "Small directives as built").
  - `.debuginfo +|-` is `-g`. As in ca65, the last one in the source
    decides for the whole object.
  - `.pagelength n|unlimited` (and `--pagelength n`), n from 32 to 127:
    a form feed and the listing's header again every n lines, as ca65.
    ca69's header is already ca65's.

**Expansions as built (milestone 6, task 1).** `tests/ca65/repeat.s`
and `define.s` compare the bytes with ca65's.

- Input sources have a kind (`InputKind` in `input.h`): a file, a
  macro's expansion, a `.repeat` (`INPUT_REPEAT`), or a `.define`'s
  replacement (`INPUT_DEFINE`). A repeat keeps its body and makes each
  pass's tokens from it, with the counter replaced. At its end the
  statement loop starts the next pass (`input_next_pass`) rather than
  popping it, so conditionals must end in the pass they start in, as
  in a macro ("'.if' has no '.endif' in this '.repeat'"). Errors in a
  pass get a note at the `.repeat` naming the pass.
- `.define` replacement is `define.c`: `define_token_source` sits
  between the input stack and the token reader. A replacement ends
  with the token after its arguments, and is popped when it runs out,
  without a TOK_EOF of its own. Conditionals count input depth without
  replacements (`input_level`), so a `.define` can stand for `.if`.
  Errors in a replacement's tokens are at the `.define`'s line, as in
  ca65; a note at the use comes only while the replacement is still
  being read.
- Found while building, the same in ca65: the token after a define's
  name is read with replacement on, so in `.define USES TWICE 5` the
  `(` that `TWICE` becomes starts a parameter list (an error in both).
  A `.endrepeat` after something on its line ends the body there.
- A repeat's lines and its `.endrepeat` are listed with the address
  before its passes; ca65 lists them with the address after. Its bytes
  are on the `.repeat` line in both.
- `.definedmacro` and `.delmacro` are for `.macro` names, as in ca65.
  Deleting a macro while it is being expanded is an error, as in ca65,
  though ca69's expansions copy their tokens.

**Token functions as built (milestone 6, task 2).** `tests/ca65/tokfunc.s`
compares the bytes with ca65's.

- The token reader takes a filter (`tokreader_set_filter`), called as
  each token becomes current; `tokfunc.c` is the Asm's. When the
  current token is `.concat`, `.ident`, `.left`, `.mid`, `.right`,
  `.sprintf` or `.string`, it reads the arguments (running the
  functions in them as they become current, as ca65's `NextTok` does)
  and leaves the result current. A string or name replaces the `)`;
  the tokens of `.left`, `.mid` and `.right` are an input source
  (`INPUT_RESULT`), followed by the token after the `)`, that comes and
  goes inside a line as a define's replacement does. Tokens a parser
  has peeked at are filtered only when they become current.
- `Asm.funcs_off` turns them off while a body is stored (`.macro`,
  `.repeat`, `.define`: ca65's raw token mode), and they don't run
  where `cond_active` is false. An `.elseif` whose condition is to be
  read makes its branch active before reading it, so that they run in
  it, as in ca65.
- As ca65, `(` and `)` don't nest in their token lists: the first `)`
  ends one (`.left(1, (2))` takes `( 2`), so lists with `)` go in `{}`.
  `.string` of something starting with a name takes the name
  (`.string(n+0)` is an error; `.string(0+n)` isn't).
- After an error the rest of the line is skipped without running the
  functions in it, and a TOK_INVALID (already reported) is left before
  the line's end, so a line gets one message.
- `.strat`, `.tcount`, `.match`, `.xmatch` and `.ismnemonic` are
  expression functions in `exprparse.c`; the parser's `value_of` and
  `is_mnemonic` callbacks give `.strat`'s index and the current CPU's
  instructions. Task 3 brought `.localchar`, `.case` and the character
  map to `.ident` and `.strat`.

**Characters and text as built (milestone 6, task 3).** `tests/ca65/text.s`
compares the bytes with ca65's.

- How text is read is a `ScanOptions` (`scanner.h`) in `AsmOptions.scan`,
  which every file's scanner points to. `--feature`, `-i`
  (`--ignore-case`), `.feature`, `.case`, `.linecont` and `.localchar`
  change it, and a change applies from the next token scanned (in
  practice, the next line). `asm_set_feature` has the table of features
  for both `.feature` and `--feature`; feature names are taken in any
  case.
- As in ca65 (checked with 2.19): `.feature`, `.case` and `.linecont`
  take `+`, `-`, `on`, `off`, or nothing for on. `.case` on means
  case-sensitive, so `.case` alone is too. `.feature addrsize` warns
  that it does nothing, as ca65 2.19 does. A cheap local's name may
  start with a digit (`@1`), but `.ident("@1")` is an error.
- `.case -` upper-cases names (identifiers and cheap locals) as they
  are scanned, so tokens already stored keep their case, as in ca65.
  Directives aren't changed; they are found in any case anyway. `-D`
  names aren't upper-cased (as in ca65), so with `-i` they can't be
  used.
- `leading_dot_in_identifiers` needs to know the keywords while
  scanning, as ca65's scanner does: `scanner.c` has ca65 2.19's list of
  them plus ca69's own (`.setdp`, `.exportdp`, `.importdp`,
  `.globaldp`). **A new ca69-only directive or function must be added
  to that list.**
- A C comment or a continuation may take lines with no token. The
  input stack reports each of them for the listing when the next token
  is read, so a statement's lines are listed with its address, and its
  bytes on its first line; ca65 lists the later lines with the address
  after the statement.
- The character map is `Asm.charmap`; the expression parser gets a
  pointer to it for character constants and `.strat`, and also takes a
  one-character string as a character constant with `loose_char_term`.
  `.byte`, `.asciiz` and `.literal` emit strings (`.literal` without
  the map); in `.byte`, a string is a string first, so `.byte "a" + 1`
  is an error, as in ca65.

**Small directives as built (milestone 6, task 4).** `tests/ca65/small.s`
compares the bytes with ca65's, apart from `.version` and `.fatal`.

- `.end` and `.fatal` set `Asm.stop`. The statement then leaves the
  input at its end of line, so the next line isn't read (not listed,
  and no errors from it). After `.end`, each open file and expansion is
  closed, from the innermost, with the usual end-of-file checks, so an
  `.if` left open is an error, as in ca65. As in ca65, the rest of the
  line after `.end` is ignored (`.end start`, as other assemblers write
  it). After `.fatal`, nothing more is checked: no errors for open
  scopes or undefined symbols. ca65 prints its fatal error without a
  position; ca69's has one.
- `.addrsize(name)` (checked with ca65 2.19): a name never seen is an
  error; one only referenced so far, or whose value isn't known yet,
  is 0 with a warning, as in ca65. An import's size is the one
  declared (absolute if none); a label in a relocatable segment has its
  segment's (as ca65's labels do); any other symbol's is its value's
  (`symtab_value_size`: a constant from 0 to 255 is direct, and any
  other is absolute, where ca65 would give 3 or 4 above $FFFF).
- `.time` is read each time it is used (`time()`), as in ca65.
  `.version` comes from the project version (`CA69_VERSION_MAJOR` and
  `_MINOR` in `version.h`).
- `.debuginfo` sets `AsmOptions.debug_info`, which the object writer
  reads at the end, so the last one decides, whatever `-g` says.
- Pages: `Listing.page_length` (from `--pagelength`, then each
  `.pagelength`) is used when the listing is written, so the last one
  decides, as in ca65. A page has that many lines, the header's 4
  included; the next starts with a form feed and the header again, once
  there is another line to write, and the header names the file of the
  line before it. Checked with ca65: pages break at the same rows, except
  that ca65 lists an empty line at the end of each file and ca69
  doesn't. `--pagelength` takes 32 to 127, or -1 for no pages, as ca65's
  does.

**Scoped names outside the assembler.** Inside the assembler, names
follow ca65. In the map, exports are by name only (an export's name is
global, as in ca65). In the label file, ld65 writes scoped labels by
their plain names (`.inner` for `pr::inner`, and two `@c` as two
lines), so `pr::inner` and `sc::inner` both appear as `inner`. ca69's
generic label file (`-Ln`) writes the qualified name instead
(`pr::inner=0x8005`): it can't be mistaken for another, and a converter
can strip the qualifier. A `vice` format (milestone 9) writes plain
names, as ld65's.

**Libraries (milestone 8).** (The outline as first decided; the plan
is under "Libraries (milestone 8)" after milestone 7's section.)
`ar69` with ar65's operations (`r` add or
replace members, `d` delete, `t` list, `x` extract, `v` more verbose),
and a library format of ca69's own, specified in `docs/LIBRARY.md`,
holding the objects whole plus an index of each member's exports.
`ld69` takes libraries on the command line (recognized by their magic,
as ld65 does), with `--lib` and `-L` / `--lib-path`, and links a member
only if it exports something an object or a member already linked
imports, until nothing more is needed (checked with ld65 2.19: of a
library of two modules, only the one a program imports from is
linked). The map names members as ld65 does (`my.lib(m1.o)`).
`.forceimport` imports a name without a reference, to pull a member
in. ld65's library groups (`-(` ... `-)`, for libraries that import
from each other) only if needed.

**An entry point (milestone 9; deferred from milestone 4).** (Revised
when milestone 9 was planned: in ld65 2.19, `-S` and `STARTADDRESS`
set only `%S`, so the entry point needs an option of its own; see
"Linker features and debug information (milestone 9)".) As ld65:
a start address set with `-S addr` (`--start-addr`) or the
configuration's `FEATURES { STARTADDRESS: default = addr; }`, the
address also allowed to be a symbol (`-S start`). (ld65 writes it only
in o65 and Atari files.) When one is given, both S-records and Intel
HEX carry it, by default, in the record the format defines for it:

- S-records: the address in the `S9` end record (0 without one, as
  now).
- Intel HEX: a type 05 (start linear address) record,
  `:040000050000<addr><sum>`, before the end record, as SRecord 1.65
  writes one (`srec_cat x.srec -o - -intel` gives `:0400000500001000E7`
  for $1000); none without a start address, as now. Type 03 (start
  segment address) is the 8086's CS:IP, which doesn't fit 16-bit
  addresses; lwlink's way, the address in the end record's address
  field (`:00<addr>01FF`, also what `srec_cat -address-length=2`
  writes), isn't what the standard defines.

The Mk2 monitor's loader, which takes Intel HEX types 00 and 01 only,
is not a constraint: it can be changed to accept type 05. (The draft
in #41 wrote no Intel HEX start record by default, for its sake.)

**Debug information (milestone 9).** Line tables in objects (`ca69 -g`)
and ld65's `--dbgfile`, in cc65's debug-info format (files, lines,
scopes, symbols, spans), after the rest of milestone 9. cc65's own
tools and some 6502 emulators read it; no 6809 tool does yet, but a
6809 emulator and debugger built like emma65
(github.com/ceharris/emma65, a 65C02 emulator and debugger) is planned
and will want the debugging detail. emma65 reads VICE label files
today; reading cc65's debug file is planned for it but not yet
implemented. Milestone 9's other label-file formats include VICE's.

**MS BASIC and legacy sources.** The Mk2 ROM's `msbasic.s` (5,400
lines; `tests/link/mk2` uses a 16-byte stand-in) is not ca69 syntax.
Translating such sources is milestone 7 (`tr69`; see "Translating
legacy sources (milestone 7)"), which makes the real BASIC available
to the Mk2 tests.

### Translating legacy sources (milestone 7)

Decided 2026-11-18, ahead of the library and linker milestones (now 8
and 9) by the user's choice. Facts about as9 were checked with as9
itself (see "Reference material" in `CLAUDE.md`).

**Goal.** Take a source written for a legacy 6809 assembler and
produce ca69 source that assembles and links to the same bytes at the
same addresses as the legacy assembler made. Faithful bytes come first;
readable output second.

**Tools.**

- `tr69`, a separate program: `tr69 [--dialect NAME] [-o out.s]
  [--ld-config out.cfg] file...` writes the translated source, and the
  linker configuration only when `--ld-config` names a file.
- `ca69 --dialect NAME` translates each source as it is read
  (transparently: nothing is written but the object). `--ld-config
  FILE` asks it to write the linker configuration the translation
  implies, under the name given; without it, none is written, and the
  user supplies a configuration of their own.
- Both use one translation library, `src/tr69/` (`tr69lib`), which
  `ca69` links. The library produces the translated text and, for each
  output line, the source file and line it came from: one source line
  can become several output lines (an `ORG` becomes `.segment` and
  `.org`), and `ca69 --dialect` reports problems at the original's
  file and line.
- The option names (`--dialect`, `--ld-config`, `--dialect-feature`)
  were proposals, and stayed as proposed when built (tasks 1, 3 and 4).

**Dialects.** The first is `as9`, the Motorola 6809 freeware assembler
that `reference/ExBasROM.asm` (the 6809 Extended BASIC that the Mk2's
`msbasic.s` was hand-ported from) was written for. Later candidates:
TSC's FLEX assembler (`reference/TSC-Flex9.pdf`), whose syntax looks
much the same but whose expressions have precedence and parentheses,
and which has macros with text substitution (`&1` anywhere, even
inside a name), `REG`, `RPT`, `IFC`, `DUP`; and lwasm. A dialect is
always named: the same line can mean different bytes in each.

**as9, as checked.** (The as11 manual, `as11v2.pdf` on the as9 page,
documents a later version of the Motorola family; this as9 lacks its
`INCLUDE`, `IFD`/`IFND`, `=`, and `CODE`/`DATA`/`BSS`/`AUTO`.)

- Lines: empty, or `*` or `;` in column 1, is a comment. A label starts
  in column 1 and runs to whitespace, with an optional `:`. The
  mnemonic is case-insensitive. Everything after the mnemonic is the
  operand, and each instruction or directive reads only what it needs:
  whatever is left is comment. So `ASLB  X2 & BET RID OF BIT 7` is all
  comment, and a translator needs the opcode table to find comments.
- Expressions are evaluated strictly left to right with `+ - * / % & |
  ^`: no precedence, and no parentheses (`2+3*4` is 20). A term is a
  number (`$` hex, `%` binary, `@` octal, decimal), `*` (the
  statement's address, also in every item of an `FDB` list), `'c` (any
  character, no closing quote), or a symbol, with an optional leading
  `-`. Anything else is a term worth 0 that ends the expression, and
  the rest of the line is comment: `(2+3)*4` is 0, `$'$'` is 0 (a `$`
  with no digits), and `FCB $80+'R',3` is one byte, `$D2`, its `',3`
  being comment. None of these is reported.
- `<` before an operand forces direct (keeping the low byte: `<$1040`
  is `$40`), `>` extended.
- Sizes: a symbol not yet defined when first read (a forward
  reference) gives the largest form: extended, a 16-bit index offset,
  a 16-bit PC-relative offset. A defined value below $100 is direct;
  the direct page is always 0 (there is no `SETDP`). `0,X` is `,X`.
- Directives: `ORG`, `EQU` (label required), `FCB` (a value above $FF
  is truncated with a warning), `FDB`, `FCC` (the first character is
  the delimiter; no values), `RMB` (no bytes), `ZMB`/`BSZ` (zeros),
  `FILL value,count`, `END` (ignored; no start address), and listing
  controls `OPT`, `PAG`/`PAGE`, `NAM`/`NAME`, `SPC`, `TTL`. Several
  files on the command line are assembled as one source.
- Output: `s19` writes S-records at their addresses; `bin` writes all
  bytes end to end whatever their addresses, so the reference images
  come from the S-records.

Checked further while planning (as9's `as.c`, `do9.c`, `eval.c`,
`pseudo.c`, `util.c`, and probes):

- Names start with a letter, `_` or `.`, and go on with those, digits
  and `$`. They are case-sensitive (`strcmp`); mnemonics and register
  names aren't. A name may be a mnemonic: `ExBasROM.asm` and
  `msbasic.s` both have `SWI`, `SWI2` and `SWI3` (the only clashes with
  ca69's mnemonics in either, of some 1,100 labels; none is a register
  name).
- `cpx` is another name for `cmpx` (same entry in as9's table, every
  mode). `sys n` writes `swi` ($3F) and then the low byte of `n`, cut
  down silently like any 8-bit value (probed: `sys 300` gives
  `3F 2C`). Neither BASIC source uses either.
- A label gets the address before its statement, on any directive
  except `EQU` (on `ORG` too: the address before the new origin). A
  name defined twice is an error ("Symbol Redefined"); a label whose
  value differs between the passes, a phasing error.
- `END` does nothing: lines after it are still assembled. Several
  files on the command line are one source, their lines numbered on
  from one file to the next.
- Mnemonics are the 6809's (no 6309), plus `cpx` (`cmpx`) and `sys n`
  (`swi` followed by the byte `n`).
- How an operand is read: `#` first is immediate; a `,` anywhere before
  the first blank, indexed; `[` first, indirect; else direct or
  extended. Register names are matched by prefix but only when followed
  by a blank, the end, or one of `,+-];*` (so `DATPTR,X` is no
  register). `A,X`, `B,X`, `D,X` are accumulator offsets. Register lists
  and `TFR`/`EXG` pairs end at the first character that isn't part of
  them. Whatever is left after the operand is comment.
- Values that don't fit are cut down, silently except that `FCB` warns
  about a value above $FF: an 8-bit immediate, a `<` operand and an
  8-bit offset keep the low byte;
  `FDB` and 16-bit operands keep the low 16 bits. ca69 reports all of
  these as errors.
- Indexed sizes: forced `>` is 16-bit and `<` 8-bit, even for 0; else
  0 is `,R`, -16 to 15 is 5-bit (not indirect), -128 to 127 is 8-bit.
  `,PCR` likewise from the distance. ca69 gives the same bytes for each
  forced form (checked: `>0,x`, `<0,x`, `<l,pcr`, `>l,pcr`, `[>l]`).
- Errors (lines marked `ERROR` in the listing, the count at the end):
  an unknown mnemonic, a missing `]` or `FCC` delimiter, a branch out
  of range, a bad register, and the like.

**How `msbasic.s` differs from `ExBasROM.asm`.** Besides the Mk2 port
(console I/O through the monitor, variables at $10 rather than 0, an
entry jump at $DB00, no vector table) and non-ASCII characters dropped
from comments: 18 expressions parenthesized for lwasm's precedence
(`TOK_USR EQU *-FUNC_TAB/2+$7F` is `$83` in as9; lwasm without the
parentheses would give another value, without an error), `#'"` given
a closing quote, and `CMPA $'$'` made `CMPA #'$'`. That last is a
typo in the original: as9 assembles it as `CMPA $00` (`91 00`),
direct. ca69 reads CRLF line ends and non-ASCII bytes in comments as
they are (checked).

**Translation.**

- Rewrite only what ca69 reads differently; keep the original's names,
  case, layout and comments otherwise. Labels get a colon, `*` comment
  lines and trailing comments get `;`, directives become ca69's.
  Mnemonics keep their case. Each field stays in its column where the
  rewritten text leaves room.
- The output starts with a few lines of its own: a comment naming the
  source and dialect, `.setcpu "6809"`, and the `.feature`s it needs
  (`dollar_in_identifiers` for `$` in a name,
  `leading_dot_in_identifiers` for a leading `.`).
- A label or `EQU` whose name is a mnemonic (on any CPU) is defined
  as `::SWI3:` or `::SWI3 = ...`, which ca69 reads as a definition
  where a bare `SWI3` would be the instruction; uses of the name are
  left as they are. No feature is needed (ca65 does the same; its
  `ubiquitous_idents` allows only macros named like instructions, not
  labels, and ca69 leaves it out). Register names need nothing. A
  `.` other than first in a name, which ca69 can't read, becomes `_`
  (`_` added again while the result is taken), everywhere, with a
  note at the definition.
- Expressions are parsed by the dialect's rules and written as ca65
  expressions with the same value, with parentheses where ca65 would
  group them differently. Constants ca69 doesn't read (`@17`, `''`)
  become hex. `%` becomes `.mod`.
- Where as9 does something accidental (a term worth 0, text after an
  expression dropped as comment where a list or more expression could
  follow), the translation gives the bytes as9 gave and a warning.
- What as9 reports as an error, `tr69` reports as an error too, and
  writes nothing for that line: an image as9 made with errors is no
  reference.
- Values: as9 cuts down silently what ca69 rejects (above). Where the
  translator can't show that a value fits (it knows numbers,
  characters, and `EQU`s made of those; not labels or `*`), it writes
  `.lobyte(...)` for an 8-bit place (an `FCB` item, an 8-bit
  immediate). A value it knows is out of range is cut down the same
  way, with a warning. (Counted on `ExBasROM.asm`: 18 of its 427 8-bit
  immediates, the `TOK_*` values made from `*`, and none of its 413
  `FCB` items.) 16-bit places are left as they are: addresses fit, and
  a value that doesn't is an error in ca69, to be fixed by hand.
- Directives: `FCB` is `.byte`, `FDB` `.word`, `FCC` `.byte "..."`
  (split around a `"`, which ca65 strings can't hold; non-ASCII bytes
  as numbers), `RMB` `.res n`, `ZMB`/`BSZ` `.res n, 0`, `FILL v,n`
  `.res n, v`, `EQU` `name = value`, `OPT l`/`OPT nol` `.list on`/`off`;
  `END`, `PAG`/`PAGE`, `NAM`/`NAME`, `SPC`, `TTL` and other `OPT`s
  become comments (not `.end`: as9's `END` doesn't end the source).
- `cpx` becomes `cmpx`, and `sys n` becomes `swi` and `.byte n` on two
  lines, `n` treated as any 8-bit value (`.lobyte` where needed, as
  above). Both give as9's bytes (checked against as9).
- Parentheses (decided by the user): by default the `as9` dialect
  reads them as as9 does, `(` being a term worth 0 that ends the
  expression, with a warning. An option enables them as an extension,
  grouping as usual within as9's left-to-right order, for sources like
  `msbasic.s` that were given parentheses for another assembler. No
  source that worked with as9 contains them, but the default stays
  faithful to as9. The option is proposed as `--dialect-feature
  parentheses` (for both `tr69` and `ca69`, by analogy with
  `--feature`), its name to be settled with the others.
- A forward reference, as as9 sees it (the translator tracks
  definitions in source order), gets `>` so that ca69 gives the
  largest form too (checked: `>` reproduces lwasm's and as9's bytes for
  extended, indexed and `,PCR`).
- `*` in item k of a data list becomes `*-k*size`, since ca69's `*` is
  each item's own address.
- Each `ORG` starts a segment of its own (named from its address,
  `ORG_DB00`, with `_2` and so on for a second `ORG` to the same
  address) that begins with `.org`, so labels are constants and sizes
  are chosen as as9 chose them. A label on the `ORG` line stays at the
  end of the block before. Code or a label before the first `ORG` is
  in a block at 0, as as9's origin is. A block can mix reserved space
  and bytes (`ExBasROM.asm`'s page-0 block has the `GETNCH` routine at
  $7C), and blocks only reserving space may overlap others (its `RMB`
  block at $FFF2 lies under the vector table at $FFF0).

**The linker configuration** (`--ld-config FILE`). One memory area per
block, starting at its address and running to $FFFF (ld69 doesn't
check areas against each other, and as9 doesn't check either), with
one segment in it. A block with bytes goes to the output file; a block
of reserved space only is `type = bss` with `file = ""`. The output is
S-records (`FILES { %O: format = srec; }`), which keep each block at its
address as as9's `s19` does; a binary image of blocks scattered through
memory is rarely wanted. The user can edit the configuration (to crop
to a ROM, say) or write their own. Checked with ld69: overlapping
areas, a `bss` block under bytes, and S-records out of blocks in
several areas all work.

**`ca69 --dialect`.** `ca69` translates the source file with the
library and reads the result, so translation and assembly are one
step. Only the source file named on the command line is translated
(as9 has no `INCLUDE`); several as9 files assembled as one need `tr69`,
which takes several and writes one source. The input stack takes a
line map with the text: tokens' positions, and so diagnostics, give
the original file and line, and the listing shows the translated lines
under their original numbers. Columns in tokens' positions are the
translated text's; the translator's own messages give the original's
columns, which it knows. `--ld-config` and `--dialect-feature` work as
in `tr69`.

**As built in task 1** (decided while building it, 2026-11-19; open to
review like the rest):

- `tr69` needs `--dialect` (a dialect is always named). Without `-o`
  it writes the first file's name with `.s` for its extension, and it
  won't write over an input file. After an error it writes nothing, as
  `ca69` and `ld69` don't.
- The first lines: `; Translated by tr69 from NAME (as9 dialect).`,
  then `.setcpu "6809"` and the `.feature`s, at the column of the
  source's first mnemonic. The linker configuration names each memory
  area after its segment.
- Directives tr69 writes (`.byte`, `.res`, `.lobyte`, `.segment`,
  `.org`, ...) take the case of the line's mnemonic: `FCB` becomes
  `.BYTE`, `fcb` `.byte`.
- Comments: a trailing comment gets `; `, placed so that its text keeps
  its column where there is room; `*` comment lines get `;` for the
  `*`. Trailing blanks are dropped, and fields are padded with spaces.
- `<` and `>` on a value: kept where ca69 reads them as as9 does, on
  direct or extended and on indexed operands; `<` on an 8-bit value
  (`FCB`, an 8-bit immediate) becomes `.lobyte()`; elsewhere (`FDB`, a
  16-bit immediate, `EQU`, a branch, `[...]`) both change nothing in
  as9 and are dropped.
- Values cut down (planned for task 2, done here): `.lobyte()` around
  an 8-bit value not known to fit, in `FCB`, `FILL`'s value, an 8-bit
  immediate and `sys`'s byte, with a warning when the value is known
  and doesn't fit. `cpx`, `sys` and `*` in data lists are done too.
- Characters: `'c` becomes `'c'`, or hex for `'`, `\`, control
  characters and DEL. A byte above $7F is negative, as as9 reads a
  signed `char` (on the machines it was written for, and on the Mac
  the reference images come from): `(-23)`. `FCC` puts runs of
  printable characters in strings and the rest (`"`, bytes above $7F,
  control characters) as numbers.
- Numbers: decimal with leading zeros is written without them; a
  constant that wraps past 32 bits is written as the wrapped value, in
  hex.
- Accidents, refined on `ExBasROM.asm`, which has 140 `FCB $80+'R'`
  and 10 `LEAX $-01,X`: a closing quote after a character, at the end
  of an operand, is harmless (as9 leaves it as comment) and isn't
  reported, but before more of a list it ends the list (`FCB 'R',2`
  is one byte) and is. `$-01` is 0-01, the value meant, and isn't
  reported; `$-10` (0-10, not -$10) is. A term worth 0 before `+`
  (`+5`) isn't reported either. What's left in `ExBasROM.asm` is the
  `CMPA $'$'` typo.
- Errors, as as9's: an undefined symbol, a name defined twice, a label
  not starting with a letter, `_` or `.`, `EQU` without a label, `FCC`
  without its closing delimiter, `FILL` without its comma, an unknown
  `OPT`, an unknown mnemonic (6309 ones included), division by zero
  (as9 crashes). tr69's own: a label as9 accepts but no expression can
  use (`X+1`), an `ORG` to an address tr69 can't work out (it knows
  numbers, characters and `EQU`s of those) or outside $0000-$FFFF, and
  a symbol defined later in `ORG`, `EQU`, `RMB`, `ZMB` or `FILL`'s
  count (as9 takes it as 0 in its first pass, and then reports a
  phasing error or misplaces code).
- as9 crashes on a source that turns its listing on with `OPT l` and
  off again with `OPT nol`, when run without a listing (it opens the
  listing only if the first pass ended with it on, then writes to it in
  the second), so `tests/as9` doesn't use them (`tests/as9/README.md`).
- `ExBasROM.asm` already translates to as9's bytes, at as9's addresses
  (checked with `srec_compare`): its forward references all reach
  addresses above $FF, which ca69 sizes as as9 does. Task 4's check of
  it should pass as soon as the tool exists.

**As built in task 2** (2026-11-19):

- `>` is written where as9 chooses a size and the operand uses a symbol
  not yet defined (in source order): direct or extended operands, and
  indexed offsets, `,PC` and `,PCR` ones and indirect ones included.
  Nowhere else: immediates, branches, data and `[addr]` (always 16
  bits) have no size to choose. A `<` given wins, as in as9.
- as9's leniencies, kept: a `#` before a `lea` operand (read as
  indexed), before a value for the read-modify-write group and `jmp`
  (read as direct or extended; task 1), and before a branch target (a
  term skips `#`s). `0,X+` is written `,X+`, `,PC` and `,PCR` get their
  offset of 0 written (`,PCR` with a warning: it is the address 0), and
  `<,X` is `<0,X`.
- as9's errors for operand forms are tr69's: an offset other than 0
  with an increment or decrement, steps other than 1 or 2, a step of 1
  indirect, both at once, PC with them, an index register other than
  X, Y, U, S (PC and PCR, for offsets), `tfr`/`exg` registers of
  different sizes or PCR, and a stack's own pointer pushed or pulled.
- Checked by hand with as9's `w` option, which prints what as9 takes as
  comment on each line: on all 4,511 statement lines of `ExBasROM.asm`,
  the comment starts where tr69's does, except where as9's own report
  is known to be imprecise (after `A,X`, `B,X` and `D,X`, where it
  doesn't step over the register) and the closing quotes tr69 takes
  into the operand on purpose.

**As built in task 3** (2026-11-19):

- The scanner holds the line map, so every position it makes, its own
  messages' included, is the original's: line n of the translated text
  is reported as the map's entry n, keeping the column in the
  translated text. The input stack counts lines in the text (the line
  each token starts on, `Scanner.tok_line`), not in positions, as
  several translated lines share an original one. Lines past the map
  (the end of the file) go on from its last.
- tr69's own lines (the first few) are the original file's with no line
  (`file.asm: error: ...`). The listing shows the translated lines, as
  it shows no line numbers (ca65's format); its page headers name the
  original file.
- `--ld-config` needs `--dialect`, and is written only when the object
  file is (no errors, no `--dump-code`). `--dump-tokens` translates too,
  showing the original's lines.
- `tests/as9` runs each test both ways: `as9_NAME` through `tr69`,
  `as9_dialect_NAME` through `ca69 --dialect`.

**As built in task 4** (2026-11-20):

- `--dialect-feature parentheses`, in `tr69` and `ca69` (`ca69` needs
  `--dialect` with it, as with `--ld-config`): a `(`, where a term may
  start, reads an expression up to its `)`, which is then one term; a
  missing `)` is an error. Inside, as outside, the reading is strictly
  from left to right (`(2+3*4)` is 20), and the translation adds
  parentheses as anywhere else (`((2+3)*4)`). An unknown feature is an
  error. The library takes it as a field of `Tr69Options`, set by
  `tr69_set_feature`.
- `msbasic.s` needs nothing else: with the feature, it translates
  without a warning, to `msbasic.bin`, and to all of lwasm's
  `msbasic.hex` (whose page-0 bytes, at $8C-$97, the crop to
  `msbasic.bin` leaves out).
- `tr69 --dump-lines` (a debugging option; it writes no file) prints
  each line of the translation after its source's `FILE:LINE` and a tab
  (`-` for tr69's own lines). `tools/tr69check.py` matches lines through
  it, as the plan for the comment check asked.
- `tools/tr69check.py` has four checks, run by name or all by default:
  `exbasrom` (as9 run on the spot; the bytes through `tr69` and through
  `ca69 --dialect`), `comments`, `msbasic` (both ways too), and `mk2`.
  It reports, but doesn't skip, a check whose inputs are missing. On
  `ExBasROM.asm`'s 4,511 statement lines, the comment check finds 4,363
  starting at the same place, 7 after an accumulator offset and 141
  after a closing quote; as9 takes `;` comments silently, which the
  check allows for.
- The Mk2 runs the real BASIC: the ROM of `tests/link/mk2`, built with
  the translation's bytes from $DB00 as its `msbasic.bin`, started with
  the monitor's `DB00J`. The check types `PRINT 2+3*4` and a short
  program using `REM`, `IF`/`ELSE`, `LEFT$`, `MID$`, `READ` and `DATA`
  (tokens whose values `msbasic.s` makes with parentheses), and checks
  the answers. BASIC's cold start clears the first 1K of RAM, the
  ACIA's ring buffer with it, so input typed before its `OK` is lost:
  mk2emu got `-q cycles`, which types each line once the Mk2 has
  printed nothing for that long, as someone waits for a prompt.
- The README for `tr69` was `docs/TR69.md`, beside `OBJECT.md` (there
  was no top-level README yet); it is now the manual's chapter on
  `tr69`, `docs/manual/src/tr69.md` (milestone 10, task 1).
- Size: about 115 lines of non-test source (counting neither comments
  nor blank lines), and the tool, about 400 lines of Python.

**Tests.**

- Unit tests of the library (fields, comments, expressions, each
  directive and operand form, names, forward references) comparing the
  translated text, and command-line tests of `tr69` and `ca69
  --dialect` (`ca69_output_test`).
- `tests/as9/`, as `tests/ca65/`: small as9 sources of our own
  (`NAME.asm`) with as9's S-records (`NAME.s19`), written by a
  developer tool, `tools/as9ref.py` (`update` and `check`; the build
  never needs as9). ctest's `as9_NAME` translates with `tr69` (writing
  the configuration), assembles, links to S-records, and compares the
  two S-record files as memory: the bytes at each address, whatever the
  records' lengths and order, by a small program in `tests/support/`.
- Acceptance, as developer checks outside ctest, since neither source
  is in the repository (both are Microsoft's), by a tool,
  `tools/tr69check.py`: `reference/ExBasROM.asm` gives the bytes of
  as9's S-records (made on the spot), and `../mk2/rom/msbasic.s` gives
  `msbasic.bin` (made by lwasm; the `$DB00`-`$FFFF` part of the
  output), which `tools/mk2emu` can then run as the Mk2's BASIC.
  `msbasic.s` has parentheses, which as9 doesn't, so its check enables
  the parentheses extension. The tool also checks where comments start
  (added to task 4 by the user, 2026-11-19, from #53): as9's `w` option
  prints what as9 takes as comment on each line, and on each statement
  line tr69's comment must start at the same place, but for the known
  exceptions (as9's report after `A,X`, `B,X` and `D,X`, which doesn't
  step over the register, and the closing quotes tr69 takes into the
  operand). Lines are matched through the translation's line map, not by
  counting the lines tr69 adds.

**Tasks** (planned 2026-11-18, task 2 narrowed when task 1 was built;
estimates in lines of non-test source):

1. **The library, `tr69`, and data.** `src/tr69/` (`tr69lib` and
   `main.c`): reading lines (CRLF, non-ASCII bytes) into fields and
   comments; labels and names (`::` for mnemonic names, `.` inside a
   name, the `.feature`s); expressions by as9's rules, written for ca65,
   with the accident warnings; the directives; `ORG` blocks as segments
   and `--ld-config`; instructions passed through with their operands'
   expressions rewritten, finding the comment by the opcode table's
   operand kinds. `tests/as9/`, `tools/as9ref.py` and the S-record
   comparison. Estimated at 650; built, it is about 1,450 (counting
   neither comments nor blank lines), as reading each operand form the
   way `do9.c` does (immediate, indexed with offsets, accumulators,
   auto-increment and indirect, `,PCR`, register lists and pairs) is
   what finds the comment, and was most of task 2; values cut down,
   `cpx` and `sys`, and `*` in data lists came with it.
2. **Forward references and as9's operand errors.** Forward references
   (as as9 sees them, in source order) and `>`; the errors `do9.c`
   reports that the translation leaves to ca69 or lets through: offsets
   with auto-increment, increments other than 1 or 2, `,R+`/`,-R`
   indirect, both at once, PC with them, an index register other than
   X, Y, U or S, register sizes and PCR in `tfr`/`exg`, pushing S on S
   or U on U; and as9's leniencies, `#` before a `lea` operand or a
   long branch's target. as9's "comment doesn't start with a comment
   symbol" warning (its `w` option) shows where it thinks each operand
   ends, a check on the reading. About 200.
   Built: about 65 more lines (most of it was in task 1).
3. **`ca69 --dialect`.** The line map in the input stack, positions in
   diagnostics and the listing, `--dialect` and `--ld-config` in `ca69`
   (`--dialect-feature` moved to task 4, with the only feature). About
   250; built, about 160.
4. **Parentheses and acceptance.** `--dialect-feature parentheses` in
   both programs (the option is new in both); `tools/tr69check.py` (`ExBasROM.asm` against as9,
   `msbasic.s` against `msbasic.bin`, and where comments start against
   as9's `w` option); the Mk2 ROM with the real BASIC
   running under `tools/mk2emu`; a README for `tr69`. Milestone 7 done.
   About 150, and the tool.

Each task depends on the one before. Task 1 can't produce every
program's bytes on its own (forward references come in task 2), so its
`tests/as9/` sources use backward references.

### Libraries (milestone 8)

Planned 2026-11-21, from the outline under "Milestones 5, 6, 8 and
9". Checked with ar65 and ld65 2.19, by probes and their source (cc65
Git 16258d812: `src/ar65/`, `src/ld65/library.c`, `main.c`,
`filepath.c`). The library format is specified in `docs/LIBRARY.md`.

**What ar65 does** (checked):

- The command is `ar65 <operation> lib file...`: `r` adds or replaces
  members (`a` too, for compatibility), `d` deletes, `t` lists (`l`
  too), `x` extracts, and `v`, as a separate argument before the
  operation (`ar65 v t x.lib`) or as `tv`, makes it more verbose. Only
  the first letter of the operation counts, and the operation ends
  the command line: everything after the library is a file.
- A member is named by the file name without its directories
  (`d/l1.o` is `l1.o`). `r` with a name already there replaces that
  member in its place (silently, unless the file is older than the
  member: ar69 leaves modification times out, below); otherwise the member goes at the
  end. The same name twice in one command leaves one member, the last.
  `r` creates the library if there is none ("Library 'x' will be
  created" with `v`); `d`, `t` and `x` need one to exist.
- `r` checks that each file is an object of the version ar65 reads
  ("'c.s' is not an object file" otherwise). An export already
  exported by another member is a warning ("External symbol 'used' in
  module 'l1.o', library 'w3.lib', is duplicated in module 'dup.o'"),
  and both stay.
- `t` prints the members' names in library order, one per line; with
  `v`, each name after its size in bytes (`%5lu `). `v v` with `r` or
  `d` prints each member's exports as the index is written
  (`Module 'l1.o' (1 exports):` then `  used`).
- `x` finds the member by the file name's last part and writes it to
  the file as named (`x t.lib out/l1.o` writes `out/l1.o`), byte for
  byte as it was added. `d` of a member that isn't there is a warning
  ("Module 'nothere.o' not found in library 't.lib'").
- Every change writes the whole library again; an error leaves the old
  one.

**What ld65 does** (checked):

- An input file is a library or an object by its magic, whatever its
  name. A file named `*.lib`, or given with `--lib`, is looked for in
  the current directory, then each `-L`/`--lib-path` directory, then
  the directory in `LD65_LIB`; one named `*.o` or given with `--obj`,
  likewise with `--obj-path` and `LD65_OBJ`. Other names are used as
  given. (ld65 also looks under `CC65_HOME` and a directory compiled
  in.)
- Files are taken in command-line order, and a library is searched
  where it appears: a member is linked if it exports a name that an
  object or member already linked imports and nothing has exported
  yet. The search goes through the library's members in library order,
  again and again, until a pass adds nothing; so a member can pull in
  another member of the same library, before or after it. A later
  object's imports are never looked for in an earlier library (`ld65
  t.lib m.o` leaves `m.o`'s imports unresolved), and a library's
  imports are never looked for in an earlier library either, except in
  a group (below).
- The members linked are added, in library order (not the order they
  were needed in), where the library is on the command line: their
  pieces of each segment come after those of the objects before the
  library and before those after it. Probe: `m.o` imports `used`
  (in `l1.o`, which imports `helper`, in `l2.o`) and forces `forced`
  (`l3.o`); with the library `l4 l1 l3 l2 l5`, `CODE` is `m.o`, `l1`,
  `l3`, `l2`. A library none of whose members is needed is dropped
  without a message.
- The map's module list names a member `t.lib(l1.o)`, the library as
  it was found.
- `-u sym` (`--force-import sym`, with `sym:addrsize` for an address
  size) imports `sym` as if an object did, wherever on the command line
  it is: ld65 takes the options before any file. An unresolved forced
  import is an error without a position.
- `-(` ... `-)` (`--start-group` ... `--end-group`) makes a group:
  every library in it is searched again and again, together, until
  nothing is added (`ld65 m.o u.lib v.lib` fails when `v.lib`'s member
  imports from `u.lib`; with the two in a group it links).
- The configuration's symbols (`define = yes`) are made after the
  libraries are searched, so they don't count as exported in the
  search: an import of `__CODE_SIZE__` links a member that exports
  that name, and the link then fails with a duplicate.
- `.forceimport name` in ca65 is `.import` written to the object even
  if nothing refers to `name`; ca65 doesn't write an import nothing
  refers to (nor does ca69). It takes `name: direct` as `.import` does.

**ar69.** As ar65, with these decisions:

- `ar69 [v...] OP lib [file...]`, `OP` one of `r` (`a`), `d`, `t`
  (`l`), `x`, with `v` allowed as its second letter (`tv`, `rv`); `-h`
  / `--help`, and `-V` / `--version` as in the other programs (ar65's
  version is `V`, an operation). The messages are ar65's, in ca69's
  form (`ar69: warning: ...`; `diag.h`).
- A member's name is the file name after its last `/` or `\`, on every
  platform. Names are compared exactly (case matters, as in ar65).
- `r` checks each file by decoding it as an object (so a damaged object
  is refused, not only a wrong magic), and takes its exports for the
  index from it.
- The new library is built in memory and written with `write_file`
  once every operation has worked, so an error leaves the old file.
- `x` writes the member's bytes exactly as `r` read them, so an
  extracted object is identical to the one added (a test compares
  them).
- No modification times (decided by the user in review of #57): ar65
  records each file's, warns when replacing a member by an older file,
  and gives an extracted file the member's time. Standard C can't read
  or set them (`src/` uses no POSIX APIs), and without them a library
  depends only on its members' bytes and order: the same inputs always
  make the same file, which tests can compare.
- `od69` also reads libraries (recognized by their magic): it prints
  the index, then each member as it prints an object, after a line
  naming it. It is how the tests see the index.

**ld69.** As ld65, with these decisions:

- Libraries by magic; `--lib FILE` and `--obj FILE`; `-L DIR` /
  `--lib-path DIR`, `--obj-path DIR`, `LD69_LIB` and `LD69_OBJ`, used
  as ld65's are (current directory, then the options' directories in
  order, then the variable's one directory). Not `CC65_HOME`'s
  equivalent or a compiled-in directory: ld69 installs no libraries.
- The search as ld65's: at the library's place, members in library
  order, repeated until nothing is added, the configuration's symbols
  not counting. Each member linked is an object like any other, named
  `lib(member)` (`mk2.lib(monitor.o)`) in the map and in messages that
  name an object.
- `-u sym` / `--force-import sym[:size]`, the size `absolute` (`abs`)
  or `direct` (the 6809 names: "Direct page segments"), taken before
  any file as in ld65. Unresolved, it is reported as "unresolved import
  'sym' (forced with -u)".
- Library groups stay out unless needed (decided earlier, under
  "Milestones 5, 6, 8 and 9"). They would be about 40 lines in task 2:
  the search already loops over a library, so a group just loops over
  several.

**ca69.** `.forceimport name[: direct], ...`, as `.import`, the import
written to the object whether or not anything refers to it.

**Tests.**

- Unit tests of the library format (round trips, and each rejection
  `docs/LIBRARY.md` lists), as `objfile`'s.
- Command-line tests of `ar69` (`ca69_output_test`): what `t`, `v t`
  and `v v r` print, warnings and errors, and the library's contents
  through `od69`; `x` compared byte for byte with the object added.
- Link tests in `tests/link/`, as the others: a member pulled in by an
  object, a member by another member (before and after it in the
  library), members in library order, an unneeded library, an object
  after the library left unresolved, `-L` and `--lib`, `-u`, and the
  map's `lib(member)` names. Expected images as for the other link
  tests (from lwasm, the same program at fixed addresses).
- Tests compared with ld65: `tests/ca65/` takes tests of several
  modules, some of them in libraries made with ar65 (by
  `tools/ca65ref.py`) and ar69 (by ctest), linked in a given order, so
  member selection and order are checked against ld65's, not only
  against the probes above. The form of such a test (a file naming its
  modules, libraries and command line) is settled in task 3 (under
  "`.forceimport` and acceptance as built").
- Acceptance (the milestone table): the Mk2 ROM's modules other than
  `vectors.s`, which imports `monitor` and `acia_isr`, in `mk2.lib`
  (`monitor acia stdio registers`); `ld69 vectors.o mk2.lib` gives
  `mk2.bin`, the same image as from the objects (every member is
  needed, and in library order they come in the same order as in
  `ld69_link_mk2`'s command line, since `vectors.o` has only
  `VECTORS`). The map is compared too, the same as `mk2.map` but for
  the members' names.

**Tasks** (estimates in lines of non-test source):

1. **The library format and `ar69`.** `docs/LIBRARY.md` (drafted with
   this plan); `src/common/libfile` (model, encoding, decoding);
   `src/ar69/` with `r`, `d`, `t`, `x`, `v`; `od69` on libraries.
   About 550.
2. **Libraries in `ld69`.** Libraries on the command line by magic,
   the search and the members' order, `lib(member)` names, `--lib`,
   `--obj`, `-L`/`--lib-path`, `--obj-path`, `LD69_LIB`/`LD69_OBJ`,
   `-u`/`--force-import`. About 350.
3. **`.forceimport` and acceptance.** `.forceimport` in `ca69`; tests
   of several modules compared with ld65 (`tools/ca65ref.py` and
   `tests/ca65/`); the Mk2 ROM from `mk2.lib`. Milestone 8 done. About
   80, and the tool's part.

Task 2 needs task 1; task 3's acceptance needs both, though
`.forceimport` alone depends on nothing.

**Libraries as built (milestone 8, task 1).** About 840 lines of
non-test source (estimate 550): `libfile.c` about 470, of which some
90 repeat `objfile.c`'s decoding helpers (reporting the first problem,
reading little-endian fields and counts), `ar69` about 225, and
`od69`'s part about 65. Details settled while building it, each as
ar65 does unless said:

- `v` as a separate argument counts before the operation only; as the
  operation's second letter (`tv`, `rv`), it counts for every
  operation, where ar65 counts it only for `t`. Other letters after
  the first are ignored, as in ar65 (`ar69 rs` is `r`).
- `t` takes the library and at most one more argument, which it
  ignores; more is "too many arguments".
- `d` takes members' names as written (`d x.lib puts.o`); `r` and `x`
  take file names, and use the part after the last `/` or `\`.
- Every write (`r`, `d`) warns once for each pair of members that
  export the same name, naming the earlier one first: "export 'putc'
  of member 'putc.o' in library 'dup.lib' is duplicated in member
  'alt.o'". The library is written all the same.
- `v` with `r` on a library that doesn't exist prints "ar69: Library
  'x.lib' will be created."; `v v` with `r` or `d` prints each member's
  exports as the library is written: "Member 'puts.o' (1 export):",
  then "  puts" (ar65: "Module ... (1 exports)").
- `x` stops at the first member it can't find or file it can't write
  (files written before then stay), as ar65 does.
- The other messages, in ca69's form: "library 'x.lib' does not
  exist", "member 'getc.o' not found in library 'x.lib'" (an error for
  `x`, a warning for `d`), "cannot make a member name from 'dir/'", "no
  library name given", "no object files to add" (to extract; "no
  members to delete"), "unknown operation 'q'", and a decoder's "not a
  valid object file" or "not a valid library" with what is wrong.
- `od69 x.lib` prints a line per member, `member puts.o: 254 bytes,
  exports puts` (`no exports` for none), then each member after a
  blank line and `x.lib(puts.o):`, as an object is printed.
- As in object files, the string table starts with the empty string
  (`strpool`'s id 0), so the example in `docs/LIBRARY.md` is 396 bytes,
  not the 392 the plan's draft said.

**Libraries in ld69 as built (milestone 8, task 2).** About 350 lines
of non-test source (estimate 350), in `link.c` (the search, forced
imports) and `main.c` (options and search paths). Details settled
while building it:

- The linker records, for each name, whether what is linked so far
  imports or exports it; a name imported and not exported is what a
  member must export to be linked. The search uses the library's
  index; a member is decoded when it is chosen, and its imports count
  from then on, in the same pass. A member that isn't a valid object
  is an error then (`t.lib(bad.o): not a valid object file: ...`), and
  only then: one never needed is never decoded.
- An error in one input still doesn't stop the others being read, so
  each is reported; a library after an error is searched with what was
  read, and nothing is linked.
- Extensions, as ld65 reads them: `.lib` and `.a` are libraries, `.o`
  and `.obj` objects, each in lower or upper case. A name with no such
  extension is used as given, unless `--lib` or `--obj` says what it is
  (`--lib alib`).
- A directory is joined to a name with `/` on every platform (as
  ld65), which Windows accepts. `LD69_LIB` and `LD69_OBJ` each name
  one directory, as ld65's variables do. "input file 'x.lib' not
  found" when no directory has it.
- `-u` and `--force-import` take `SYM`, `SYM:absolute` (`abs`) or
  `SYM:direct`; another size is "address size 'zp' is unknown (use
  absolute or direct)". Unresolved, "'x' is imported with -u, but
  nothing exports it" (the plan had "unresolved import 'x' (forced
  with -u)"; this is the message for an object's import, with "with
  -u"); a direct forced import of an absolute symbol warns, as an
  object's does. A forced import marks its symbol as referenced (the
  map's R), but the map's imports list doesn't show it.
- Options that take a value take it as the next argument (`-L dir`),
  as ld69's others do; ld65 also takes `-Ldir`.
- Tests: `tests/link/lib/` (its README), with expected images from
  lwasm at fixed addresses, and unit tests in `test_link.c` (a member
  pulled in on a second pass, one later in the same pass, a damaged
  member). cmake takes `-L` as its own option, as it does `-C`, so the
  test of `-L` runs `ld69` directly.

**`.forceimport` and acceptance as built (milestone 8, task 3).** About
45 lines of non-test source (estimate 80) in `ca69`, and about 90 in
`tools/ca65ref.py`. Details settled while building it, checked with
ca65 2.19:

- `.forceimport name[: size], ...` takes what `.import` takes. The
  import is written after those used (ca65 orders its imports
  otherwise, which no link depends on). A name is the same import
  whether it is forced in a scope or the file's (imports are by name).
- As in ca65 ("Redeclaration mismatch"), a name can't be imported with
  both `.import` and `.forceimport`, in either order: "'f' was imported
  with .import, so it can't be imported with .forceimport". Forcing a
  name twice is allowed, with the same size; defining it is an error,
  as for any import; `.global` of a forced import leaves it imported.
- Tests of several modules in `tests/ca65/` (its README): a directory
  `NAME` of modules, every `.s` file in it, with a file `link` of lines
  `library LIB MODULE...` (members in that order) and one `link
  ARG...` (the linker's arguments after the configuration and output);
  `NAME.bin` and `NAME.cfg` beside the directory, as for one source.
  `tools/ca65ref.py` makes the libraries with ar65 and ctest with ar69;
  cmake reads the link file when it configures the build. Three tests:
  `modules` (objects only, segments and imports both ways),
  `libsearch` (the probe under "What ld65 does", with a member pulled
  in by a later one, `.forceimport`, and an unneeded library) and
  `liborder` (an object after a library, two libraries exporting a
  name, `--force-import`).
- Acceptance: `ld69_link_mk2_lib` makes `mk2.lib` with `ar69` and
  links `vectors.o mk2.lib` to `mk2.bin`. Its map, `mk2-lib.map`, is
  committed rather than derived from `mk2.map`: besides the members'
  names, `vectors.o` is first in its list of modules (the plan said
  only the names would differ).

### Linker features and debug information (milestone 9)

Planned 2026-11-21, from the outline under "Milestones 5, 6, 8 and 9"
("An entry point", "Debug information") and milestone 4's deferred
list. Checked with ld65 and ca65 2.19, by probes and their source (cc65
Git 16258d812: `src/ld65/config.c`, `cfgexpr.c`, `main.c`,
`mapfile.c`, `exports.c`, `dbgsyms.c`, `dbgfile.c`). The four questions the plan raised were settled by the
user in review of #61 (each marked "decided" below).

**What ld65 does** (checked):

- **Expressions in the configuration.** `+ - * /`, unary `+` and `-`,
  parentheses, numbers and symbol names (`cfgexpr.c`). A memory area's
  `start` and `size`, and a `SYMBOLS` value, may name symbols that are
  defined later (the configuration's, `-D`'s, or an object's export)
  and are evaluated when the areas are placed; other values (`align`,
  `offset`, a segment's `start`, `fillval`, `STARTADDRESS`) must be
  constant when they are read. Its configurations use this for a stack
  at the top of RAM: `size = $C000 - __STACKSIZE__ - %S`.
- **`SYMBOLS`.** `name: type = export, value = expr;` defines a symbol
  (the probe's `base: type = export, value = stk * 2 + 1` is $1001
  with `stk` $800); `type = weak` defines one unless `-D` or an object
  defines it; `type = import` imports it, as `-u` does: an error if
  nothing exports it ("s.cfg:5: Error: Unresolved external 'imp'").
  `type` is required. `addrsize = zp` (or `abs`, `far`, `long`) gives an
  address size; a symbol's own is absolute.
- **`-D sym=value`** (`--define`) defines a constant: `$hex`, or C
  syntax (`0x10`, `010`, `16`). It overrides a weak symbol; defining a
  name that an object or `SYMBOLS` also exports is "Duplicate external
  identifier".
- **`%S`, `-S` and `STARTADDRESS`.** `%S` in the configuration is a
  number: `-S addr` (`--start-addr`), else `FEATURES { STARTADDRESS:
  default = addr; }`, else $200. That is all ld65 does with it: in 2.19
  the start address is not an entry point and is written to no output
  (the outline under "Milestones 5, 6, 8 and 9" took it for one).
  Probe: `start = %S` places `MAIN` at $200, and `-S $2000` at $2000.
- **Memory areas, `define = yes`**: `__MAIN_START__`, `__MAIN_SIZE__`,
  `__MAIN_LAST__` (the address after the last byte placed: $210 for
  16 bytes at $200) and `__MAIN_FILEOFFS__` (its offset in its output
  file).
- **`run = AREA`.** A segment's bytes go where `load` places them, in
  the load area's output, and its labels have run addresses: with
  `DATA: load = ROM, run = RAM, define = yes`, `__DATA_LOAD__` is its
  place in `ROM` ($8008), `__DATA_RUN__` its place in `RAM` ($400), and
  a `.dbyt dlab` in it gives $400. The map's segment list shows the run
  address. `align` aligns the run address and `align_load` the load
  address ("ALIGN_LOAD attribute specified, but no separate LOAD and
  RUN memory areas assigned" is a warning, without `run`).
- **`offset = n`** places a segment at that offset from its area's
  start, as `start` places it at an address; the gap before it has
  the area's `fillval`.
- **A segment's `fillval`** fills the space inside it: `.res` space
  and the padding before an aligned piece (`DATA: fillval = $ee` gives
  `d1 ee ee ee d3` for `.byte $d1` `.res 1` and an `.align 4`ed piece
  of another module). Gaps between segments still take the area's.
- **Label file** (`-Ln`): VICE's format, `al 008000 .start` (the value
  with 6 hex digits, uppercase), every export sorted by name, then the
  labels of each object assembled with `-g` (an exported label again).
- **Debug file** (`--dbgfile`): cc65's text format, version 2.0. A line
  `info` gives the number of each kind of record, then one line per
  record, each with an `id`: `file` (name, size, modification time, the
  modules that read it), `lib`, `mod` (an object, its main file and
  library), `seg` (name, start, size, address size, type, output file
  and offset in it), `line` (file, line number, the spans it made;
  macro lines `type=2`, with `count`, the nesting), `span` (segment,
  start, size, and optionally a `type`), `scope` (name, module, kind,
  size, parent, the symbol naming it, its spans), `sym` (name, address
  size, size, scope or parent, the lines defining and referring to it,
  value, segment, `lab` or `equ`), `csym` (C symbols, from `.dbg`) and
  `type` (cc65's type strings, for data spans). ca65 writes the files,
  lines and modules even without `-g`; with `-g` it adds the spans,
  scopes and symbols. Probe: a 17-line source with a `.proc`, a macro
  and an included file gives 14 lines, 11 spans, 2 scopes and 6 symbols.

**ld69.** As ld65, with these decisions:

- Configuration expressions as ld65's (the same operators, and the
  same rule for which values may be evaluated late). ld69's values are
  numbers and names today, so this replaces how values are read.
- `SYMBOLS` as ld65's, with ca69's address-size names: `addrsize =
  direct` or `absolute` (`abs`), not `zp`, `far` or `long` (as
  everywhere: "Direct page segments"). A `type = import` symbol is a
  forced import, reported as `-u`'s are.
- `-D sym=value` and `--define sym=value`, the value as ld65 reads it
  (`$hex` or C syntax). cmake takes `-D` as its own option, so tests
  use `--define` (as they use `--config`).
- `%S`, `-S addr` / `--start-addr addr` and `STARTADDRESS` exactly as
  ld65's, default $200.
- Memory areas' `define = yes` with ld65's four symbols. `bank` stays
  out (ca69 has no `.bank`), as do the `FORMATS` section and segment
  `type = overwrite`, unless a use appears.
- `run`, `align_load`, `offset` and segment `fillval` as ld65's. The
  map's segment list shows run addresses, as ld65's; `-vm` also lists
  `__NAME_LOAD__` and `__NAME_RUN__`, which differ now.
- **An entry point (decided in review of #61).** ld65 has none for
  S-records or Intel HEX, so ld69's is its own: `-e SYM` / `--entry
  SYM` (lwlink's option), where `SYM` is a symbol (an export, a
  configuration symbol, `-D`'s) or a number, written as the outline
  decided: the `S9` record's address, and an Intel HEX type 05 record
  before the end record. Without it, output is as now. `-S` keeps
  ld65's meaning (`%S` only), not the outline's (both): a ROM's entry
  is its reset routine, not the area's start, so the two are different
  addresses in the configurations ld69 is for.
- **Label-file formats.** `--label-format vice` (with `-Ln`) writes
  VICE's `al 008000 .start` lines for the same symbols, in the same
  order, as the generic file (`--label-format generic`, the default),
  with plain names (`.inner` for `pr::inner`, as decided under
  "Scoped names outside the assembler"). emma65 reads this format.

**ca69 and the object format: debug information.**

- `ca69 -g` writes what ld65's debug file needs, in new object sections
  (`docs/OBJECT.md`): each file's size (the files section has names
  already), line records (file, line, the spans of bytes each line
  made, macro expansions marked with their nesting), scopes (name,
  kind, parent, size, spans) and every symbol (labels and constants,
  with scope, size, the lines that define and refer to it). Without
  `-g`, objects stay as they are, and the debug file has files,
  modules and segments only. (ca65 writes line records without `-g`;
  they say only which lines were read, and ca69 has kept objects
  unchanged without `-g` since milestone 4.)
- **Modification times (decided in review of #61).** The debug file
  records each source file's modification time, which ca65 reads with
  `stat`, a POSIX call (MSVC has `_stat`). ld69 writes 0
  (`mtime=0x00000000`), as libraries leave times out (decided in
  review of #57): standard C can't read them, and an object then
  depends only on its sources. The size is recorded, since standard C
  can find it. (Not chosen: a `stat`/`_stat` wrapper in `fileio`,
  which would make `-g` objects differ each time a file is touched.)
- **Address sizes in the debug file (decided in review of #61).** ld65
  writes `zeropage`, `absolute`, `far` or `long`. ld69 writes
  `direct` or `absolute`, the 6809 names, as everywhere else. cc65's
  own reader (`src/dbginfo/dbginfo.c`) skips the value, so it reads
  ld69's files; a reader written from ld65's files may expect
  `zeropage` (the plan proposed it, for that reason).
- **`.dbg` (decided in review of #61).** ca65's `.dbg file`, `.dbg
  line`, `.dbg func` and `.dbg sym` let a compiler put its own source's
  lines and C symbols in the debug file. Left out, unless a compiler
  for ca69 appears; `ca69 --dialect` already gives the original
  source's lines (its line map), which `-g` records directly. So the
  debug file has no `csym` records.
- `od69` prints the new sections.
- The `type` records (cc65's type strings for data spans) are settled
  in the task: written as ld65 writes them if a reader needs them,
  else left out (`info` gives 0).

**Tests.**

- `tests/ca65/` (one source or several modules, each with its own
  configuration): `SYMBOLS`, expressions, `--define`, `%S` with
  `--start-addr` and `STARTADDRESS`, memory areas' symbols, `run`,
  `align_load`, `offset` and `fillval` are all CPU-independent, so
  ld65 makes the expected images. The link files' arguments use long
  options (`--define`, `--start-addr`).
- Link tests (`tests/link/`, images from lwasm at fixed addresses) for
  a 6809 program copying its `DATA` from ROM to RAM (`run`), and for
  the entry point in S-records and Intel HEX, the files checked with
  `srec_cat` as the Mk2's are.
- Unit tests of the configuration's expressions and of the new object
  sections (round trips, as `objfile`'s).
- The label file in VICE's format, and the debug file, compared with
  expected files; each expected file checked by hand against what ld65
  writes for a CPU-independent source (the differences listed in a
  README: ld65's segments that ca69 doesn't write, ids in another
  order, modification times).
- Acceptance (the milestone table): each feature as ld65 2.19, where
  ld65 has it; the Mk2 ROM's debug file names its sources' lines at
  the addresses `mk2.map` gives.

**Tasks** (estimates in lines of non-test source):

1. **Expressions and symbols in the configuration.** Expressions,
   `SYMBOLS`, `-D`/`--define`, `%S` with `-S`/`--start-addr` and
   `FEATURES { STARTADDRESS }`, memory areas' `define`. About 400.
2. **Load and run addresses.** `run`, `align_load`, `offset`, segment
   `fillval`; the map at run addresses. About 250.
3. **Entry point and VICE labels.** `-e`/`--entry` in `S9` and Intel
   HEX type 05, `--label-format vice`.
   About 120.
4. **Debug information in objects.** `ca69 -g`'s new sections (file
   sizes, lines and spans, scopes, symbols), `docs/OBJECT.md`, `od69`.
   About 500.
5. **`--dbgfile`.** `ld69` writes cc65's debug file from them. About
   400. Milestone 9 done.

Tasks 1 to 3 are independent of 4 and 5 (2 builds on 1's expressions
only where `run` areas' starts are expressions); 5 needs 4.

**Expressions and symbols in the configuration as built (milestone 9,
task 1).** About 850 lines of non-test source (estimate 400), half of
it in `config.c` (expressions, pending values, `SYMBOLS`, `FEATURES`),
the rest in `link.c` (the configuration's symbols, the new order of a
link) and `main.c` (`-D`, `-S`). Details settled while building it,
checked with ld65 2.19:

- **Which symbols count in library searches.** ld65 reads its options
  (`-D` among them, wherever they are on the command line), then the
  configuration, then the input files, and makes the weak symbols and
  the memory areas' and segments' symbols after the files. So `-D`'s
  symbols and `SYMBOLS`'s exports count as exported, and its imports
  as imported (pulling in the members that export them, as `-u`
  does), but weak symbols don't: a member that exports a weak
  symbol's name is linked, and its export is the one used
  (`tests/ca65/cfglib`, `deflib`). ld69 reads the configuration before
  the files too, and notes those names when the link starts.
- **`%S`** is the start address where it is read: `-S`'s, else that of
  a `STARTADDRESS` earlier in the file, else $200. A `STARTADDRESS`
  after a memory area doesn't change the area (`tests/ca65/startaddr`).
- **When values are computed.** A value without names is computed as
  the file is read, and checked as numbers were. One that names a
  symbol is computed by the linker before it places the segments, so
  any attribute may name a symbol whose value doesn't depend on
  placement: `-D`'s, a `SYMBOLS` export or weak symbol, or an object's
  constant export, which overrides a weak one (`tests/ca65/stacksize`,
  cc65's `__STACKSIZE__`). ld65 allows names only in a memory area's
  `start` and `size`; elsewhere they must be constants already defined
  when the value is read. Naming a label, or a symbol the linker makes
  for a segment or memory area, is "the size of memory area 'ROM' can't
  depend on 's', which isn't known until the segments are placed"; a
  name nothing defines is "'x' is used in the linker configuration,
  but nothing defines it", at the name.
- A negative value is taken as its 32 bits, so it is too large ("start
  must be at most $FFFF"). Division by zero is an error at the `/`.
- So the linker now defines its symbols and finds its imports before
  placing the segments: an unresolved import or a duplicate is
  reported before a segment that overflows, where it was reported only
  once placement had worked.
- The order of the symbols (the label file's order): `-D`'s and
  `SYMBOLS`'s exports in order, the memory areas' (`__M_START__`,
  `__M_SIZE__`, `__M_LAST__`, `__M_FILEOFFS__`), the segments', the
  objects' exports, then the weak symbols nothing else defines.
  `__M_LAST__` is the address after the area's last segment, not
  counting `fill = yes`'s padding, and `__M_FILEOFFS__` the bytes
  written for the areas before it in its file (0 for an area without
  one), as in ld65 (`tests/ca65/cfgsyms`). In the map, the
  configuration's symbols are `[linker generated]`; `START` and `LAST`
  are labels (`L`), the others constants (`E`), as in ld65.
- Messages: "'imp' is imported by the linker configuration, but
  nothing exports it" at its `SYMBOLS` entry (ld65: "Unresolved
  external"), "'x' is already defined by the command line (-D)" (ld65:
  "Duplicate external identifier"), "invalid symbol definition '9x=1'
  (use -D SYM=VALUE)", "invalid start address '$10000' (use $0000 to
  $FFFF)", "the start address is given twice". In the configuration:
  "symbol 's' needs a type (type = export, import or weak)", "symbol
  's' needs a value (value = ...)", "symbol 's' is imported, so it
  can't have a value", "symbol 's' is defined twice", "the CONDES
  feature is not supported", "unknown feature 'x'", "STARTADDRESS
  needs a default (default = address)", "STARTADDRESS is given twice",
  "the default start address must be a number" (it may not name
  symbols, as in ld65), and "the formats section is not supported".
- `-D` and `-S` take ld65's numbers: `$hex`, or C's (`0x` hex, a
  leading `0` octal, decimal). `-D`'s value is any 32-bit number,
  `-S`'s $0000 to $FFFF.
- Tests: `tests/ca65/` (`cfgsyms`, `cfglib`, `deflib`, `startaddr`,
  `stacksize`, images from ld65), unit tests in `test_config.c`
  (expressions, pending values, `SYMBOLS`, `FEATURES`) and
  `test_link.c` (the symbols' values, library searches, errors), and
  command-line tests of `-D` and `-S`.

**Load and run addresses as built (milestone 9, task 2).** About 280
lines of non-test source changed, 170 more than before (estimate 250),
in `config.c` (the attributes) and `link.c` (placement). Details
settled while building it, checked with ld65 2.19 (its `config.c`
`CfgProcess`, `bin.c` `BinWriteMem`, `segments.c` `SegWrite`):

- **Placement**, as ld65's: each memory area's segments are those that
  run or load in it, in `SEGMENTS` order. Where a segment runs, `start`,
  `offset` or `align` place it and its pieces; where it only loads,
  `align_load` does. It takes up its size in both areas, so either can
  overflow, and an area's `__M_LAST__` counts both kinds.
- **Order.** ld69 aligns each piece at its run address, so a segment's
  size is known only once it is placed where it runs (ld65 aligns
  pieces from the segment's start, and warns when that start isn't
  aligned enough). So an area that a segment loads in is placed after
  the area it runs in: areas are placed in `MEMORY` order, and one
  that needs another placed first places it then. Two areas that each
  need the other first are an error ("can't place segment 'Y' in memory
  area 'B': it runs in 'A', which can't be placed until 'B' is"); ld65
  has no such case, and no configuration of the usual kind (code and
  data loaded in ROM, run in RAM) makes one.
- **Fill values.** Gaps between segments (and before an aligned,
  `start` or `offset` segment, or an `align_load`ed one) take the
  area's `fillval`. The space inside a segment (`.res`, `.align`, the
  padding between pieces) takes the segment's `fillval`, by default its
  load area's, in its load area and in its run area alike
  (`tests/ca65/runload`).
- **A run area's image.** ld65 leaves a segment that only runs in an
  area out of that area's file: the bytes after it come right after
  those before it, so they are no longer at their addresses' offsets
  (it does the same with `bss` segments). ld69 keeps an area's image at
  its addresses, as it already did for `bss`: the segment's space there
  is uninitialized (its `fillval`, where the image includes it).
  ld65's and ld69's files differ only when such an area is written and
  holds bytes after the segment; the tests' run areas have `file = ""`.
- **`offset`** is a run address from the run area's start, at most
  $FFFF. `start` and `offset` together are an error ("segment 'S' has
  both a start and an offset"); ld65 also rejects `align` with either,
  but ld69 has taken `align` with `start` since milestone 2 (the address
  must be a multiple of it), and takes it with `offset` the same way.
  An offset past the area's end is "segment 'VEC' is at offset $11,
  past the end of memory area 'ROM' (size $10)", and one before the
  segments ahead of it "segment 'VEC' is at offset $2, but the segments
  before it in 'ROM' end at offset $3" (ld65 warns that it is too
  small, then fails with an overflow).
- `align_load` is a power of two up to $10000, as `align` is (ld65 takes
  any number). Warnings, as in ld65: `align_load` on a segment that runs
  where it loads ("does nothing"), and a `bss` segment with a run area
  apart from its load area (space is kept in both, as in ld65).
- `__NAME_LOAD__` is the load address and `__NAME_RUN__` the run
  address; the map's segment list is at run addresses, as in ld65
  (`tests/link/run.map`). S-records and Intel HEX
  have each segment's bytes at its load address.
- `bank` stays unsupported ("memory area attribute 'bank' is not
  supported").
- Tests: `tests/ca65/runload` (two modules: `run`, `align_load`,
  `fillval` in `.res` space, `.align` and between pieces, `bss` after a
  run segment) and `tests/ca65/offset` (`offset` with `fill = yes`,
  `start` in the run area), images from ld65; `tests/link/run` (a 6809
  ROM that copies its code and data to RAM and calls the code, checked
  against lwasm) and its map; unit tests in `test_config.c` and
  `test_link.c` (placement, fill values, the errors).

**Entry point and VICE labels as built (milestone 9, task 3).** About
140 lines of non-test source (estimate 120), in `main.c` (the
options), `link.c` (the entry point, the end records) and `map.c` (the
format). Details settled while building it:

- **`-e SYM` / `--entry SYM`** takes a symbol name (a letter or `_`,
  then letters, digits or `_`) or a number as `-S` reads one (`$hex`,
  `0x` hex, octal, decimal), from $0000 to $FFFF; anything else is
  "invalid entry point '1x' (use a symbol, or an address from $0000 to
  $FFFF)", and a second `-e` is "the entry point is given twice", both
  before any file is read. A symbol is an import, as `-u`'s: it pulls
  in the library member that exports it, and nothing exporting it is
  "'nope' is imported by -e, but nothing exports it". Any symbol an
  import can name will do (an object's export, `SYMBOLS`'s, `-D`'s, the
  linker's), not a label that isn't exported. Its value must be an
  address: "the entry point 'big' is $12345, which is not an address".
- **Where it is written.** Every S-record file ends with `S903<addr>`
  (`S9030000FC` without `-e`, as before), and every Intel HEX file has
  `:04000005` `0000<addr>` before `:00000001FF` (no type 05 record
  without `-e`, as before). A link that writes several such files
  writes the entry point in each, since ld69 can't tell which one a
  loader starts from. Raw binary has nowhere for it, and gets no
  warning: a configuration may write a binary ROM image and S-records
  for the same link. `srec_info` reads the address in both formats
  (`tests/link/hex-entry.srec`, `hex-entry.hex`), and `srec_cat`
  converts one to the other.
- **`--label-format vice`** (with `-Ln`) writes `al %06X .NAME`
  lines, as ld65 does: the value's 32 bits in at least 6 uppercase hex
  digits (`al FFFFFFFF .konst` for -1, as ld65), and a scoped label by
  its plain name (the part after the last `::`; cheap locals `@c`, as
  ld65's `.@c`). The symbols and their order are the generic file's:
  ld65 sorts the exports by name, then lists the `-g` labels in
  reverse, and lists an exported label twice; ld69's VICE file has the
  same lines as ld65's otherwise (checked with `tests/link/scopes.s`
  rewritten for ca65: `tests/link/scopes-vice.lbl`). `--label-format
  generic` is the default; an unknown format is "unknown label-file
  format 'ld65' (use generic or vice)". Without `-Ln` the option does
  nothing, as `-vm` without `-m`.
- Tests: `ld69_link_entry_srec` and `_ihex` (`tests/link/hex.s` with
  `-e start` and `--entry 0xE000`), `ld69_label_file_vice`, the option
  errors, and unit tests in `test_link.c` (a library member pulled in
  by `-e`, both end records, the link errors).

**Debug information in objects as built (milestone 9, task 4).** About
1,300 lines of non-test source (estimate 500), a quarter of them
comments: `objfile.c` and `objprint.c` (the four sections: the model,
encoding, the checks made when reading, `od69`'s output), `dbginfo.c`
(what the assembler records as it reads) and `objout.c` (the spans,
scopes and symbols written). The format is in `docs/OBJECT.md`, "Debug
information". Details settled while building it, checked with ca65 and
ld65 2.19 (probes, and ca65's `lineinfo.c`, `macro.c`, `toklist.c`):

- **Sections.** Symbols (id 7), lines (8), scopes (9) and file sizes
  (10), each written only if it has entries; without `-g`, objects are
  byte for byte as before. The symbols section replaces milestone 4's
  labels section (id 7, changed in place as the format is unpublished):
  each label that section held is a symbol now, so ld69's label file
  takes the labels that aren't exported from the symbols, with the
  names of their scopes from the scopes (`pr::inner`, as before).
- **Lines as ca65 records them.** While a statement is assembled, the
  line of the innermost file being read is active, and so is the body
  line each macro expansion and each `.repeat` being read is at. A line
  that calls a macro, or ends a `.repeat` (ca65 reads the body after
  `.endrepeat`), so has all the expansion's bytes; an `.include` line
  has none, as the included file's lines replace it. A macro's body
  line is type 2 with the number of expansions open (`count=2` inside
  a nested one); a `.repeat`'s is type 0 with the number of `.repeat`s
  open. A line is its file, line, type and count, so a body line read
  twice is one line with two spans (ca65's `line=20,count=1,span=4+3`).
  The lines written are those that made bytes, or define or refer to a
  symbol written. ca65 also keeps the lines of `.endproc`,
  `.endscope` and `.endstruct`, which define its hidden symbols for a
  scope's size, and writes lines for macro arguments (type 3); ca69
  writes neither.
- **Symbols**: every label and constant (`=`, `.set`, structure and
  enum members, `-D`'s) but unnamed labels, and each import the object
  has, as ca65's debug symbols; an export is flagged. A variable is one
  symbol with its last value and the lines of all its definitions, as
  in ca65 (`def=14+8`). A cheap local belongs to the label or constant
  whose definition started its scope (ld65's `parent=`), or to none
  after a scope's end. Sizes as `.sizeof` gives them: a label's is its
  line's bytes, a member's its member's. Definitions and references
  record every line active (`def=16+18` for a macro's `.local` label:
  the call and the body line); `.export` and `.global` count as
  references, as in ca65. A constant whose value names an import that
  nothing else uses is written without a value, so that `-g` doesn't
  add an import the link would then need.
- **Scopes**: the symbol table's, in order: the file's (its size the
  bytes of `CODE`, as ld65 gives the module's scope), `.scope`, `.proc`
  (with its label), `.struct`/`.union` (its size) and `.enum` (none),
  each `.scope` and `.proc` with a span in each segment it put bytes in.
  An anonymous scope's name is empty; ca65 names it `$anon-SCOPE-0001`,
  which task 5 makes up when it writes the debug file.
- **Files**: the main file, included files and `.incbin` files, each
  once, with its size; a translated source (`ca69 --dialect`) the
  original's. `tests/data/scopes.s` is checked out with LF line ends on
  every platform (`.gitattributes`), as `scopes.od69` records its size.
- **Recorded always.** `.debuginfo` can turn `-g` on anywhere in a
  source, so the assembler records the lines and uses on every
  assembly, and writes them only if `-g` is on at the end (as it did
  the labels).
- cc65's `type` records (types of data spans) are left out: no 6809
  tool reads them, and they can be added later as a section of their
  own (a minor version).
- Tests: round trips, the layout and the checks of each section
  (`test_objfile.c`), the information for sources with macros, cheap
  locals, `.org`, imports, variables, structures and scopes
  (`test_objout.c`), and `od69`'s output (`scopes.od69`). Compared by
  hand with ld65's debug files for the same sources (6502 versions):
  the same lines and spans, scopes, sizes and symbols, but for the
  differences above.

**The debug file as built (milestone 9, task 5).** About 650 lines of
non-test source (estimate 400): `src/ld69/dbgfile.c` (520, a sixth of
it comments), the `--dbgfile` option, and in `link.c` each module's
name and library and two helpers the `seg` records share with
`__NAME_FILEOFFS__`. Checked with ld65 2.19 (its `dbgfile.c`,
`dbgsyms.c`, `scopes.c`, `span.c`, `fileinfo.c`, `segments.c`) and
cc65's reader (`src/dbginfo/dbginfo.c`, which says which attributes a
record needs):

- **Records** as ld65 writes them: `version`, `info` (the counts), then
  `file`, `lib`, `line`, `mod`, `seg`, `span`, `scope` and `sym`. A
  module's lines, scopes and symbols are numbered from the last
  module's, in the object's order; ld65's are in ca65's (from its hash
  tables), so ids differ but what they name doesn't.
- **The main file (decided by the user, 2026-11-22).** cc65's reader
  needs each `mod`'s `file`, its main source file, and an object
  without `-g` didn't say which that is (its file table had only the
  files positions name, in the order the encoder met them, and a module
  with no positions had none). So the object format now says the file
  table's first entry is the file assembled, which `ca69` always writes
  (`ObjFile.files`, `docs/OBJECT.md`, "Files"); objects without `-g`
  change only where the main file wasn't first or wasn't there (an
  object that names no position is 14 bytes longer: `none.o` in the
  `ar69` tests). Not chosen: writing the file sizes section always (all
  objects change), or leaving objects as they were (the main file
  guessed, and none for a module with no positions).
- **Files** are told apart by name and size (ld65: and modification
  time, which is 0 here), each listing the modules that read it. A
  module's files are its object's file table; without `-g` their size
  is 0, which ld69 can't know.
- **Libraries**: those members are linked from, in the order they are
  searched, by the name given (or found on the library path); a member's
  `mod` names it (`lib=`). A module's name is the object file's without
  its directories (ld65's `FindName`), or the member's.
- **Segments**: those the objects have, in the order objects first have
  them (ld65's, which also lists ca65's empty `RODATA`, `ZEROPAGE` and
  `NULL`). `start` is the run address. `type=ro` only with `type = ro`
  in the configuration, as in ld65, where a segment without a type is
  `rw` (ld69's `CfgSegment.writable` now defaults to true; nothing else
  read it). `oname` and `ooffs` give the file the load area is written
  to and where the segment's bytes start there; none for a bss segment
  or an area without a file, as in ld65.
- **`ooffs` in S-records and Intel HEX (decided by the user,
  2026-11-22)**: the offset in the image the records hold, counted as
  `__NAME_FILEOFFS__` counts it (the bytes of the areas before it in
  the file). ld65 has no such formats; cc65's reader wants `oname` and
  `ooffs` together or neither. Not chosen: neither for those files.
- **Spans**: each module's lines' and scopes' spans, each once (as
  ca65 merges equal spans), numbered in order of segment, start and
  size; `start` is the offset in the segment, as ld65's. No `type=` on
  spans, and `info` has `type=0`: no 6809 tool reads cc65's types.
- **Scopes**: ld65's kinds (`scope` for `.scope` and `.proc`, `struct`,
  `enum`, none for the module's). An anonymous `.scope` or `.proc` is
  named as ca65 names it, `$anon-SCOPE-0001` or `$anon-PROC-0002`, one
  count for both in each module (ca65 counts in the source's order, as
  the object has them).
- **Symbols**: `scope=`, or for a cheap local `parent=`; `def=` and
  `ref=`; an import is `type=imp`, with `exp=`, the symbol that is the
  export, if the exporting module has debug information (as ld65). Any
  other symbol has `val=`, its value as 32 bits (`0xFFFFFFFE` for -2, as
  ld65 writes it), `seg=` if the value is one segment's address plus or
  minus constants (ld65's `GetSegExprVal`: through imports to the
  exports' values; an address in a memory area that the configuration
  defines, such as `__DATA_LOAD__`, has none), and `type=lab` or `equ`.
  A symbol written without a value (it names an import nothing else
  uses: task 4's "Symbols" above) has no `val`.
- Tests: `tests/link/dbgfile/` (`ld69_dbgfile`), whose README says how
  its expected file was checked against ld65's for the same link and
  lists the differences; cc65's `dbgsh` loads it. Milestone 9's
  acceptance, `ld69_link_mk2_dbgfile`: the Mk2 ROM assembled with `-g`
  links to `mk2.bin` still, and `dbgfile_check` (`tests/support/`)
  checks that each export has `mk2.map`'s value and each label's lines
  made bytes at its address (a label on a line of its own: the next
  line with bytes, in the same file). The unit tests check the main
  file's place in the file table (`test_objfile`, `test_objout`).

### Documentation (milestone 10)

Planned 2026-11-25. A user's manual for the suite, on the lines of
cc65's documentation (`doc/` in the cc65 source: `ca65.sgml`,
`ld65.sgml`, `ar65.sgml`, `od65.sgml`, `intro.sgml`): what each tool
does, its options and its features, how to build and install the
suite, and a project taken from start to finish. Read on the web
first, as a PDF second (on a phone or tablet: Apple Books and the
like), so one PDF of the whole manual is enough if it has a table of
contents to navigate by.

**Format: Markdown, built with mdBook** (decided, by the user, after
comparing the two the user's other projects use):

- emma65 (`ceharris/emma65`) uses mdBook: `doc/book.toml`, chapters
  in `doc/src/*.md` ordered by `doc/src/SUMMARY.md`, and a workflow
  (`pages.yml`) that runs `mdbook build doc` and deploys to GitHub
  Pages. Its HTML has a sidebar, search, and light and dark themes,
  but there is no PDF.
- Tali Forth 2 (`SamCoVT/TaliForth2`) uses AsciiDoc: `docs/manual.adoc`
  includes a file per chapter, built by hand with `asciidoctor` and
  `asciidoctor-pdf`, and the HTML and PDF are committed. Its PDF is
  the better of the two, but its HTML is one long page in Asciidoctor's
  default style.
- The web matters more than the PDF here, the project's notes are
  Markdown already (`docs/TR69.md` moves into the manual as it is), and
  mdBook is one program with no Ruby or TeX behind it.

**The PDF** is mdBook's `print.html` (every chapter on one page)
printed by headless Chrome:

```
chrome --headless --no-pdf-header-footer --generate-pdf-document-outline \
    --print-to-pdf=ca69-manual.pdf print-nested.html
```

`--generate-pdf-document-outline` turns the headings into the PDF's
bookmarks, nested as the headings are; Apple Books shows them as its
table of contents. Checked with mdBook 0.5.4 and Chrome 158 on macOS,
on a small book with parts and nested chapters:

- `print.html` gives each chapter's title an `h1`, however deep the
  chapter is in `SUMMARY.md`, and has no headings for the parts
  (`# User's guide`). So its outline is flat: a sub-chapter is beside
  its chapter, not under it, and there are no parts.
- It already starts each chapter on a new page: a `break-before: page`
  `div` between chapters, in `SUMMARY.md`'s order.
- So a script (`tools/manual-pdf.py`, Python 3 with only the standard
  library, like the other tools) reads `SUMMARY.md`, moves each
  chapter's headings down by its depth, puts each part's title before
  its first chapter as an `h1`, writes `print-nested.html` and runs
  Chrome on it. The prototype gave the outline `SUMMARY.md` has: parts,
  then chapters, sub-chapters and their sections. Headings deeper than
  `h6` stay `h6`, so chapters keep their own headings shallow.

The theme's print stylesheet leaves out the sidebar and the buttons.
No `mdbook-pdf` backend: it prints through Chrome too, as one more
thing to install, and would need the same fix.

**Layout:**

- `docs/manual/book.toml`, `docs/manual/src/` (the chapters,
  `SUMMARY.md`), `docs/manual/theme/` (stylesheets and the syntax
  highlighting), `docs/manual/examples/` (sources the chapters include,
  which ctest assembles). The book is built into the build directory
  (`mdbook build docs/manual -d <dir>`), never into the source tree.
  `docs/` keeps the developer's notes (`PLAN.md`, `OBJECT.md`,
  `LIBRARY.md`) beside it.
- **Man pages** (decided, by the user, in review of #67): one for each
  tool, `ca69(1)`, `ld69(1)`, `ar69(1)`, `od69(1)` and `tr69(1)`,
  written for the purpose in `docs/man/NAME.1.md` (name, synopsis,
  description, options, environment where the tool reads any, and a
  pointer to the manual) and made by pandoc (`pandoc -s -t man`).
  The manual's chapters don't include them: a man page is short, and a
  chapter on options says more. The `manual` target makes them in
  `build/man/`, and `cmake --install` installs them in
  `share/man/man1` when they were made. They come in task 7.
- A CMake target, `manual`, when configured with `-DCA69_MANUAL=ON`
  (off by default, so the build never needs mdBook, Chrome, Python or
  pandoc):
  the HTML in `build/manual/html/`, the PDF in
  `build/manual/ca69-manual.pdf`. The version in the manual's title and
  footer is the project's (`PROJECT_VERSION`).
- The manual's parts, after an introduction (what each tool is, and
  ca69's relation to ca65 and ld65):
  1. **Installing**: what the build needs and how to get it on macOS
     (Xcode's command-line tools, CMake from Homebrew), Debian and
     Ubuntu (`apt`), Fedora (`dnf`) and Windows (WSL2, as the project
     supports it: see "Workflow" in `CLAUDE.md`); configuring,
     building, testing, installing (`cmake --install`), and building
     the manual.
  2. **Getting started**: one small project taken through every step
     (below).
  3. **ca69**: usage and options; the source's syntax; instructions
     and their operands, 6809 and 6309 (addressing modes, `<` and `>`,
     sizes of forward references, the direct page, `.setdp` and direct
     segments); expressions; symbols and scopes; segments; macros and
     `.repeat`; conditional assembly; `.struct`, `.union`, `.enum`;
     `.define`, token and string functions; listings and debug
     information; legacy dialects (pointing at `tr69`); a reference
     to every directive, as ca65's manual has; and what differs from
     ca65.
  4. **ld69**: usage and options; the configuration file (`MEMORY`,
     `SEGMENTS`, `SYMBOLS`, `FEATURES`, expressions); output formats;
     libraries and the search for files; map, label and debug files;
     what differs from ld65.
  5. **ar69**, **od69** and **tr69** (`docs/TR69.md`, moved and
     extended).
  6. Appendices: the object file and library formats, included from
     `docs/OBJECT.md` and `docs/LIBRARY.md` where they are (mdBook's
     `{{#include}}`, which reads files outside `src/`: checked), so
     those files stay the specifications that `CLAUDE.md` says change
     with the code. Their links to `PLAN.md` and each other are
     made to work in the book or taken out.
- Syntax highlighting: mdBook's is highlight.js, which has no grammar
  for ca65's syntax or the 6809's mnemonics. The theme adds one for
  ca69 sources (directives, mnemonics, registers, numbers, strings,
  comments, labels) and one for ld69's configuration.
- Text for its readers: what the tools do, not how they were built.
  `ca69 --help` points at the manual where it now points at
  `docs/PLAN.md` (`--feature`'s list of features).

**Kept true by tests**, so the manual can't drift from the tools:

- The getting-started project and every complete example are files
  under `docs/manual/examples/`, which the chapters include (all of a
  file, or the part between `; ANCHOR: name` and `; ANCHOR_END: name`
  lines, mdBook's own markers, which it leaves out of the text; checked
  in a ca69 comment). ctest
  assembles and links them and compares their output with expected
  files, as the tests under `tests/` do.
- A test that each option in each tool's `--help` is in that tool's
  chapter on options and, from task 7, in its man page; and one that each keyword in ca69's scanner
  (`keywords` in `src/ca69/scanner.c`: ca65 2.19's, then ca69's own) has
  an entry in the directive reference, saying what ca69 does with it,
  including the 6502 directives it rejects. CMake scripts (`cmake -P`),
  without mdBook, so they run in CI as the other tests do.
- The manual's build fails on a broken link. mdBook 0.5.4 says nothing
  about a link to a missing page or to a missing heading (checked), so
  the same script checks the built pages: each link within the book
  names a page that exists and an `id` on it. The `manual` target and
  the docs workflow run it.

**Publishing** (decided, by the user, in review of #67): while the
repository is private, the manual is built locally (the `manual`
target), and the user checks the HTML, PDF and man pages with local
tools. No workflow builds it or uploads it in this milestone. GitHub
Pages isn't offered for a private repository on the free plan; when
the repository is made public, a workflow is added that builds the
manual and deploys it to Pages (the PDF linked from the introduction),
as emma65's `pages.yml` does (`CLAUDE.md` lists it with the other
steps for going public). `ci.yml` ignores the manual's Markdown,
stylesheets and scripts, but not its examples, which ctest builds: its
`paths-ignore` becomes `paths` with exclusions (`'**'`, `'!**.md'`,
`'!docs/manual/**'`, `'docs/manual/examples/**'`).

**Getting started** (decided, by the user, in review of #67: both of
the following, as two chapters of the part; the second comes in
milestone 11, question 5):

- **A small 6809 board**, the main chapter, with the detail and the
  explanation: a generic board (RAM at $0000, a 6850 ACIA, ROM at
  $E000), the primary use of the tools. One project, two modules and a
  library, through each tool: write the sources and a linker
  configuration, assemble, look at the listing, link to S-records and
  read the map, make a library of the common code and link against it,
  and look into an object with `od69` when something goes wrong. It
  isn't run, since there is no emulator of such a board to point
  everyone at. Its project is under `docs/manual/examples/`, built by
  ctest.
- **Extended BASIC on the CoCo**, brief, in milestone 11 (below): the
  Tandy Color Computer's BASIC translated with `tr69`, assembled and
  linked into ROM images with ld69's raw binary output, and run under
  XRoar, which loads ROM images (Color BASIC at $A000, Extended Color
  BASIC at $8000). It shows `tr69` on a well-known machine anyone can
  run. Milestone 10 leaves a place for it in the part's outline.

**Tasks** (estimates in lines of Markdown; each PR's text is the
review, as code is in the other milestones):

| Task | Work | Estimate |
|---|---|---|
| 1 | The book and its tools: `docs/manual/` with the introduction and the parts' outline, the theme (stylesheet, print stylesheet, the two highlight.js grammars), the `manual` target, `tools/manual-pdf.py` (the PDF's outline and the link check), `ci.yml`'s paths, `docs/TR69.md` moved in. | 150, and 400 of theme and scripts |
| 2 | Installing: CMake `install()` rules for the five tools (there are none yet), a `README.md` for the repository, the chapter on installing. | 250, and 30 of CMake |
| 3 | ca69, part 1: usage and options, syntax, instructions and operands, expressions; the options test. | 900 |
| 4 | ca69, part 2: symbols and scopes, segments, macros, conditionals, structures, text and tokens, listings and debug information, what differs from ca65. | 900 |
| 5 | ca69, part 3: the directive reference; the keywords test. | 1,200 |
| 6 | ld69: usage, options, the configuration, outputs, libraries, map, label and debug files, what differs from ld65. | 900 |
| 7 | ar69, od69 and tr69; the appendices; the five man pages, made by the `manual` target and installed, and the options test extended to them. | 400, and 350 of man pages |
| 8 | Getting started on a small 6809 board, with its project under `docs/manual/examples/` built by ctest. Milestone 10 done. | 500 |

Done when the manual builds as HTML and as a PDF with bookmarks, with
no broken links, and the man pages build and install; every option
and keyword is in the manual, and every option in its man page (the
tests); and the getting-started project builds as its chapter says.

**Questions** (a proposal for each; all settled in review of #67):

1. **GitHub Pages while the repository is private** (decided: built
   locally, with no workflow until the repository is public; see
   "Publishing" above). Proposed: the
   workflow builds the HTML and PDF on every change and uploads them as
   an artifact (downloadable from the run for 90 days), and the deploy
   job is turned on when the repository is made public. The
   alternatives: make it public first, or a paid plan, which offers
   Pages for private repositories.
2. **The machine for getting started** (decided: both the generic
   board, in detail, and the CoCo, briefly; see "Getting started"
   above). Proposed: a small generic
   6809 board (RAM at $0000, a 6850 ACIA, ROM at $E000) and a program
   that prints to the ACIA, without running it, since there is no
   emulator to point everyone at. The alternatives: the SB 6809 Mk2
   (its ROM is already a test; it could run in `tools/mk2emu`, which
   would then have to be published as a user's tool), or the Tandy
   Color Computer under XRoar, which anyone can run but which loads
   its own binary format that ld69 doesn't write.
3. **Man pages** (decided: yes, in task 7; see "Layout" above).
   Proposed: none in this milestone; `--help` and the manual cover the
   options. pandoc could make them from a page per tool later, if
   wanted. The user chose to have them in this milestone.
4. **The formats as appendices** (decided: yes, as proposed).
   Proposed: `docs/OBJECT.md` and `docs/LIBRARY.md` in the manual, as
   above, for writers of tools that read the files. The alternative is
   to leave them out, as cc65's manual leaves out its object format.
5. **The source of the CoCo's BASIC** (new, from the review; decided:
   `tomctomc/coco_roms`, for a09, so the CoCo's chapter moves to
   milestone 11 with an `a09` dialect). Not `reference/ExBasROM.asm`,
   which is a port for a board with a serial console (a UART at $A000,
   BASIC at $DB00). Which source, and for which assembler it is
   written, settled how much the chapter needs: a source `tr69`'s
   `as9` dialect reads needs only the chapter; one for another
   assembler needs a new dialect, a milestone of its own. Proposed:
   the user names the source, and the chapter moves out of this
   milestone if it needs a new dialect. The user named
   `github.com/tomctomc/coco_roms`, which is written for a09; see
   "The a09 dialect (milestone 11)".

### The book and its tools as built (milestone 10, task 1)

- **The book.** `docs/manual/book.toml`; `src/SUMMARY.md`, with the
  introduction and the outline of the parts; `src/introduction.md`;
  `src/tr69.md` (`docs/TR69.md`, moved as it is, but for its example's
  code blocks, now marked `ca69` and `ld69-config`; its pointer to
  `PLAN.md` goes when task 7 extends it). Every chapter still to be
  written is a draft in `SUMMARY.md` (`- [Title]()`), which the
  sidebar shows greyed out and `print.html` leaves out; each task
  replaces its drafts with chapters. The parts are "Installing",
  "Getting started" (with the CoCo's chapter as a draft, for milestone
  11), "ca69, the assembler", "ld69, the linker", "The other tools"
  and "Appendices". mdBook's chapter numbers (1 to 28, through the
  parts) are kept.
- **The version.** `book.toml`'s title is "ca69 User's Manual", for
  `mdbook serve` while writing; the `manual` target sets
  `MDBOOK_BOOK__TITLE` (mdBook's configuration from the environment,
  checked with 0.5.4) to "ca69 0.1.0 User's Manual". The footer on
  each page is that title, added by `theme/manual.js` from the menu
  bar, so the theme needs no copy of mdBook's `index.hbs`, which would
  have to follow mdBook's versions.
- **Highlighting.** `theme/highlight-ca69.js` registers `ca69`
  (mnemonics, registers, directives and the functions written like
  them, labels, numbers, strings, comments) and `ld69-config`
  (sections, attributes, values, `%O` and `%S`, the names being
  described, numbers, strings, comments). mdBook's highlight.js
  (10.1.1) highlights the code blocks before an `additional-js` file
  loads, leaving a language it doesn't know as plain text (with a
  console warning, not an error), so the file highlights those blocks
  again after registering the languages. Its mnemonics and registers
  are copied from `opcodes.c` and `insn.c`.
- **The PDF** (`tools/manual-pdf.py pdf`): a title page (title,
  version, the book's description) with no heading, so not in the
  outline; each part's title on a page of its own; page numbers at
  the foot of each page but the first, from `@page` margin boxes in
  `theme/manual-print.css` (Chrome's own header and footer are off).
  The script reads `SUMMARY.md` (parts, prefix and suffix chapters,
  nesting by indentation, drafts skipped), checks that `print.html`
  has as many chapters, writes `print-nested.html` beside `print.html`
  so that its links to the theme work, prints it with a temporary
  Chrome profile, and removes it. It prints in the light theme
  whatever the system's preference, and takes out `print.html`'s call
  to `window.print`. A part with no written chapters is left out of
  the PDF, since its drafts aren't printed. Code blocks aren't split
  across pages (mdBook's print stylesheet), which can leave space at
  the foot of a page.
- **The link check** (`manual-pdf.py check-links`): every `.html`
  page of the built book, `print.html` included (where mdBook turns
  links between chapters into fragments); `href` on `a` and `link`,
  `src` on `img` and `script`; links with a scheme are skipped, and a
  link out of the book is broken. Checked on a small book: it reports
  a link to a missing page and one to a missing heading, which mdBook
  builds without a word.
- **CMake.** `-DCA69_MANUAL=ON` finds `mdbook`, Python 3 and Chrome
  (`google-chrome`, `chromium` and the like on the `PATH`, or the
  application on macOS); the `manual` target builds the HTML, checks
  the links, then makes the PDF, every time it is run.
- **CI.** `ci.yml`'s `paths` as planned, and the developer tools' job
  (and `tools/linux-ci/check.sh`) compiles `manual-pdf.py` and runs
  its `--help`, as it does `golden.py`'s.
- Size: about 140 lines of Markdown (estimate 150), and about 530 of
  theme, scripts and CMake (estimate 400).

### Installing as built (milestone 10, task 2)

- **Install rules** (top-level `CMakeLists.txt`): `GNUInstallDirs`,
  included before the subdirectories so that the tests see its paths;
  the five tools in `${CMAKE_INSTALL_BINDIR}`, and `LICENSE` and
  `README.md` in `${CMAKE_INSTALL_DOCDIR}` (`share/doc/ca69`). No
  uninstall target, as CMake has none: the chapter removes the files in
  `build/install_manifest.txt`. The man pages join them in task 7.
- **A Release build** is what the chapter tells users to make; the
  default stays Debug, for working on the tools. CI builds only Debug,
  so Release was checked by hand with `-DCA69_WERROR=ON`: no warnings,
  and every test passes, with GCC and Clang (Ubuntu 24.04, in the
  image of `tools/linux-ci`) and Apple's Clang.
- **The `install` test** (`tests/install_check.cmake`) installs the
  build into `build/tests/install-test`, and checks that each tool is
  there and gives its version, and that the documents are there. It
  runs everywhere ctest does, CI included.
- **The chapter** (`docs/manual/src/installing.md`): what the build
  needs, and how to get it on macOS (Xcode's command-line tools, CMake
  from Homebrew), Debian and Ubuntu, Fedora, and Windows (WSL2 with
  Ubuntu); getting the source, building, testing, installing (to
  `/usr/local` with `sudo`, or `--prefix ~/.local` and the `PATH`),
  uninstalling, and building the manual. Its steps were followed as
  written (`git archive` for the clone, as root without `sudo`) in
  Docker on Debian 12 (CMake 3.25.1) and Ubuntu 22.04 (3.22.1), the
  oldest releases it names, and on Fedora (CMake 4.3.0): the build, the
  tests, installing in both places and uninstalling. macOS was checked
  locally; WSL2 wasn't checked.
- **`README.md`**: what the tools are, the four commands to build,
  test and install, and pointers to the manual's chapter, the manual,
  `PLAN.md` and the formats, and the license. It doesn't repeat the
  chapter.
- Size: about 210 lines of Markdown (estimate 250), and about 60 of
  CMake, the test's script included (estimate 30).

### ca69, part 1, as built (milestone 10, task 3)

- **Four chapters**: "Running ca69" (`ca69-usage.md`: messages and
  exit status, every option by group, the table of features), "The
  source" (`ca69-source.md`: statements, comments, labels, constants,
  names, numbers, characters and strings, long lines, the CPU, other
  files), "Instructions and operands" (`ca69-instructions.md`: the
  addressing modes and their forms, the 6309's operands, how sizes are
  chosen and forced, the direct page, `.setdp`, direct segments and
  their checks) and "Expressions" (`ca69-expressions.md`: values,
  terms, operators by precedence, the functions that give values,
  values known when linking, and where a constant is needed).
- Every statement about behavior was checked by assembling it with
  ca69 (the forms of every addressing mode, the ranges, the errors for
  sizes, operators and functions, `-D`, `.setdp`, the include search),
  and some were corrected that way: escapes are in strings only, not
  character constants; `.include` looks in the directories of every
  file being read, innermost first, before `-I`'s; `.defined`,
  `.const` and `.referenced` are about the source so far.
- **Links to chapters not yet written** can't be made (a draft has no
  page), so the text names them ("see "Symbols and scopes""). The
  task that writes a chapter turns the mentions of it into links.
- **Examples** (`docs/manual/examples/ca69/`): the chapters include
  `example.s` and what `--dump-code` prints for it (`example.dump`),
  and `print.s`, with mdBook's `{{#include}}`. ctest checks that
  `example.s` gives `example.dump` (`manual_ca69_example_dump`) and
  that `print.s` assembles (`manual_ca69_print`, into the build tree).
  Shorter fragments stay in the text; they were assembled by hand.
- **The options test** (`tests/manual_options.cmake`,
  `manual_ca69_options`): the options are read from `--help` (the
  first column of lines starting with two spaces and `-`, split at
  `, `), and each must be in the chapter in code, as `` `-o` `` or
  `` `-o FILE` ``. It takes the tool and the chapter, so task 6 and
  task 7 add a line each for ld69's and the others'. Checked to fail,
  naming the options missing.
- `ca69 --help` now points at the manual for `--feature`'s list.
- For "Differences from ca65" (task 4), found while writing: `:=`
  defines a constant, as `=` does; in ca65 it defines a label.
- Size: about 770 lines of Markdown (estimate 900), and about 70 of
  tests.

### ca69, part 2, as built (milestone 10, task 4)

- **Nine chapters**: "Symbols and scopes" (labels, cheap locals,
  unnamed labels, `.set`, scopes, modules and address sizes,
  references, scoped names outside the assembler), "Segments"
  (choosing one, direct segments, `.res` and `.align`, `.org` and
  `.reloc`), "Macros and .repeat", "Conditional assembly" (with the
  messages and `.assert`), "Structures, unions and enums", "Text and
  tokens" (`.define`, the token functions, the character map, how
  names are read), "Listings and debug information", "Legacy dialects"
  (a short chapter on `--dialect`, pointing at the one on `tr69`, so
  that the part's outline is all written) and "Differences from ca65",
  gathered from the differences this plan records, ca65 2.19's
  options, and the directives and features left out.
- Every example and statement about behavior was assembled with ca69,
  which corrected two things: an error in a macro's argument is
  reported at the argument in the call, not at the body's line (the
  note at the call is there either way); and with `--dialect`, the
  listing shows the translated lines, only the messages using the
  original's line numbers ("Running ca69" said otherwise, and was
  fixed).
- **Links.** The mentions of chapters in task 3's text are links now,
  and new text links to written chapters and their sections. Mentions
  of the directive reference and of ld69's chapters wait for tasks 5
  and 6.
- **Examples and their tests**: `scopes.s`, `segments.s`, `macros.s`
  and `structs.s` are included whole and assembled by ctest
  (`manual_ca69_NAME`); `listing.s` is listed both ways, and
  `tests/manual_listing.cmake` compares each listing with the one the
  chapter includes (`listing.lst`, `listing-expansions.lst`), leaving
  out the first line, which has the version, so that a new version
  doesn't change the manual's files. (CMake's `REGEX REPLACE` takes
  `^` to match again after each replacement, so the script cuts the
  first line with `string(FIND)`.)
- Size: about 990 lines of Markdown (estimate 900), with the short
  chapter on dialects that the estimate didn't count, and about 170 of
  examples and 45 of tests.

### The directive reference as built (milestone 10, task 5)

- **`ca69-directives.md`**, "Directives": all 175 keywords of the
  scanner, in four sections, each alphabetical: the directives
  (statements), the functions (in expressions), the operators written
  as words (a table), and ca65's words that ca69 doesn't support (a
  table, with what each does in ca65 and what to use in ca69). Each
  directive and function is a heading of its own, with its other names
  (the heading "`.byte`, `.byt`") and its closing directive (`.enum`,
  `.endenum`), so each has an anchor to link to; the form comes first,
  then what it does, and a link to the chapter that says more. Entries
  are short, since the chapters before have the detail.
- ca65's manual has the same split (pseudo-variables, pseudo-functions,
  control commands); ca69's puts `.paramcount`, `.time` and `.version`
  with the functions.
- **The keywords test** (`tests/manual_keywords.cmake`,
  `manual_ca69_keywords`): the keywords are read from `keywords[]` in
  `scanner.c`, and the entries from the chapter: each keyword in code
  in a heading, or in the first cell of a table's row. Each keyword
  must have an entry, and each entry must be a keyword, so an entry
  for a keyword taken out fails too. Checked to fail both ways.
  `scanner.c`'s comment on the list says so. A script run with `cmake
  -P` gets CMake's old policies unless it calls
  `cmake_minimum_required`, so its `IN_LIST` failed with CI's CMake
  3.28, while CMake 4 on the Mac, which has dropped those old
  behaviors, passed it: the script sets the policies itself now.
- **Tables' first column** (`theme/manual.css`): each code span in it
  stays on one line, but the cell may wrap between them. Keeping the
  whole cell on one line, as task 1 did, pushed the unsupported
  keywords' table off the page in the PDF.
- The introduction links to the chapter.
- Size: about 670 lines of Markdown (estimate 1,200, which assumed
  ca65's longer entries; the chapters before had already said most of
  it), and about 55 of tests.

### ld69 as built (milestone 10, task 6)

- **Six chapters**: "Running ld69" (`ld69-usage.md`: the command line,
  the order of files, messages, every option by group), "The
  configuration file" (`ld69-config.md`: the syntax, values and
  expressions, `%O` and `%S`, each section and attribute, code that
  runs elsewhere, the linker's symbols), "Output formats"
  (`ld69-outputs.md`: what binary images, S-records and Intel HEX
  hold, the entry point, and the example link), "Libraries and finding
  files" (`ld69-libraries.md`), "Map, label and debug files"
  (`ld69-maps.md`) and "Differences from ld65" (`ld69-differences.md`,
  from this plan's recorded differences and ld65 2.19's options).
- **The example** (`docs/manual/examples/ld69/`): an 8K ROM at $E000
  for a board with RAM below $8000 and a 6850 ACIA at $A000, the
  board milestone 10's getting-started chapter (task 8) is planned
  for. `rom.cfg` uses a direct segment, `run` for `DATA`, `bss`,
  `define`, `optional`, a vector segment at `start = $FFFE`, a weak
  symbol and `FILES`; `main.s` sets the stack and DP, copies `DATA`,
  clears `BSS` and calls `acia.s`. ctest links it and compares
  `rom.s19`, `rom.map` and `rom.lbl` with the files the chapters
  include (`manual_ld69_rom.*`, each in a directory of its own in the
  build tree, with the sources copied there so that the map names them
  as the chapter does), and links it again with `acia.o` in a library
  found with `--lib-path` (`manual_ld69_library`: the same
  `rom.s19`). Task 8 may build on it.
- `.gitattributes` keeps `*.s19` as written, CR LF, as `*.srec`.
- **The options test** for ld69 (`manual_ld69_options`), with the same
  script as ca69's: 26 options.
- **Links.** The ca69 chapters' and the introduction's mentions of the
  configuration, the linker's symbols, and the label and debug files
  link to these chapters now.
- Found while writing: ld65 takes `-Dsym=value` and ld69 doesn't
  (recorded under "Fixes to make", with the user's decision; fixed in #95); `-e`
  takes only a symbol an import could name, so the example exports
  `reset`.
- Size: about 610 lines of Markdown (estimate 900; the ca69 chapters
  had said much of what the linker does), about 195 of examples and
  40 of tests.

### The other tools, appendices and man pages as built (milestone 10, task 7)

- **Chapters**: "ar69, the librarian" (`ar69.md`: the operations,
  members' names, `v`, what is checked) and "od69, the object file
  dumper" (`od69.md`: each part of a dump, with two dumps the chapter
  includes). "tr69, the translator" (`tr69.md`) is extended for
  readers: the pointer to `docs/PLAN.md` gives way to one to "Legacy
  dialects", the options table has `-h` and `-V`, "How it is checked"
  says what was checked rather than which files of the repository do
  it, and its example is three files under `examples/tr69/`. Writing
  them found the chapter's `hello.cfg` out of date (`tr69` now writes
  three comment lines first), and that it said `ca69`'s listing shows
  the original's lines (it shows the translation's).
- **Appendices**: `appendix-object.md` and `appendix-library.md`
  include `docs/OBJECT.md` and `docs/LIBRARY.md` whole. Their mentions
  of `PLAN.md`, of each other and of milestones were reworded so that
  they read in both places: the source files and `docs/PLAN.md` "in
  ca69's source", and "the object file format" for `OBJECT.md`. They
  had no links to fix.
- **Man pages** (`docs/man/NAME.1.md`): name, synopsis, description,
  options (in bold, as man pages have them; the options test takes
  `**-o**` too), environment for ld69, exit status, examples for ar69
  and tr69, and see also, with the manual. The `manual` target makes
  them in `build/man/` with pandoc: `--from markdown-smart`, since
  pandoc's smart typography turns `--` into an en dash; the version
  in the footer; and the date CMake is configured on (it honors
  `SOURCE_DATE_EPOCH`) as "November 25, 2026", without a leading zero,
  since mandoc's lint doesn't parse ISO dates once pandoc escapes their
  hyphens. `cmake --install` installs each in `share/man/man1` if it
  was made (`install(FILES ... OPTIONAL)`). Checked: mandoc's lint is
  clean on macOS; Ubuntu 22.04's pandoc 2.9 makes the same pages,
  which groff renders without warnings; installed, `man -w ld69` finds
  them.
- **Tests**: `manual_ar69_options`, `manual_od69_options`,
  `manual_tr69_options` (the chapters), `manual_NAME_man_options` (all
  five man pages), `manual_od69_object` and `manual_od69_library` (the
  dumps), and `manual_tr69_hello.s` and `.cfg` (the translation).
- The installing chapter gains pandoc, and the man pages among what
  is installed. The chapters before link to `ar69` and `od69`'s.
- Size: about 145 lines of Markdown in chapters, 120 new and 25 in
  `tr69.md` (estimate 400, which counted the appendices' text; they are
  included as they were), about 415 of man pages (estimate 350), and
  about 55 of tests and CMake.

### Getting started as built (milestone 10, task 8)

- **"A small 6809 board"** (`start-board.md`), the first chapter of
  "Getting started": the board (RAM at $0000, a 6850 ACIA at $A000,
  ROM at $E000), a project of four files, and each step: the shared
  include, the serial module, the program, the configuration,
  assembling (with a mistake's message), the listing, linking to
  S-records, the map, a library, a failed link (the library before
  the object) and `od69` on the library to see why, a binary image for
  an EPROM, and where to read next.
- **The project** (`docs/manual/examples/start/`): `board.inc`,
  `serial.s` (init, getc, putc, puts), `hello.s` (greets, then echoes
  each line) and `board.cfg`. Simpler than the ld69 chapter's ROM for
  the same board (no direct page, no `run`), which the chapter points
  to as the next step. The sources are kept short enough that their
  listing lines fit the PDF's code blocks (about 76 columns; longer
  lines wrap there).
- **Tests**: `manual_start_build` assembles the modules and makes the
  library once (the fixture `manual_start`); `manual_start_hello.s19`,
  `_hello.map`, `_library` (the same S-records from the library) and
  `_od69` compare with the files the chapter includes;
  `manual_start_wrong_order` matches the error it shows; and
  `manual_start_listing` compares the listing. The chapter shows parts
  of the listing and of the `od69` dump with mdBook's line ranges
  (`{{#include file:4:36}}`, `file:1:1`; a single number would be "from
  that line on").
- The typo's message (`hello.s:8:18`) and the 8192-byte binary image
  were checked by hand; they are in the text, not in files.
- Size: about 250 lines of Markdown (estimate 500, which assumed the
  chapter would explain more that the chapters after it now do), and
  about 90 of project files and 70 of tests.

### The a09 dialect (milestone 11)

Outlined 2026-11-25, from question 5 of milestone 10 (review of #67),
and planned 2026-11-25. A second dialect for `tr69` and `ca69
--dialect`: a09, the 6809 assembler of L. C. Benschop and Hermann
Seib, for the sources of the CoCo's ROMs; and the getting-started
chapter that milestone 10 left a place for: Extended BASIC on the
CoCo, translated, linked into ROM images and run under XRoar.

**The sources** (`github.com/tomctomc/coco_roms`, commit 3bce10f,
read 2026-11-25): `cocodefs.asm` (the CoCo's memory map: RAM
variables by `RMB` in an `ORG $0000` block, and the ROMs' and I/O
page's addresses by `RMB` in an `ORG $8000` block, which make no
bytes), `bas.asm` (Color BASIC 1.0 to 1.3 and 2.0, at $A000),
`extbas.asm` (Extended Color BASIC 1.0, 1.1 and 2.0, at $8000),
`disk.asm` (Disk BASIC 1.0 and 1.1, at $C000) and `supbas.asm` (Super
Extended BASIC 2.0, at $C000, NTSC or PAL), 18,500 lines from the
"Unravelled" books. Its `Makefile` builds 14 images with a09 and checks
each against the original's SHA-1: an acceptance check byte for byte,
as `ExBasROM.asm` was for milestone 7. Checked 2026-11-25 (the user
allowed running its `Makefile`): `make verify` gives "OK" for all 14,
eight 8K images, two 16K and two 32K. Its `a09` rule runs `gcc` by
name, which on the main workstation is Homebrew's GCC 14, whose headers
don't fit the macOS SDK; building `a09` first with `cc -w -o a09 a09.c`
gets round it. The repository has no license,
and the code is Microsoft's and Tandy's, so none of it is copied here:
a developer tool reads a checkout beside this one (`../coco_roms`), as
`tools/tr69check.py` reads milestone 7's sources, and the chapter says
where to get it.

**How the Makefile builds** each ROM: a09 reads a file of symbols and
the ROM's source as one source, with the version from the command line
(`-DVERBAS=13`). The file of symbols is one a09 writes (`-Y`, an option
coco_roms added) from the ROM before: `cocodefs.asm`'s for Color BASIC,
Color BASIC 2.0's for every Extended BASIC (so Extended BASIC 1.0 is
built against Color BASIC 2.0's addresses), and Extended BASIC 2.0's
for Disk and Super Extended BASIC. No two sources define the same name.

**What a09 does** (from `coco_roms`' `a09.c`, which is a09 with
changes for these sources, and checked with the stock a09 1.61 and
1.68 on the main workstation: 1.68 has all of the changes the sources
need, `FCS` included, and only lacks `-Y`):

- Lines in Motorola's style: a label in column 1, no colon; `;`
  comments; `*` in column 1 for a comment line. Names may contain `.`
  (`INT.JUMP`) and are case-insensitive: a09 upper-cases them. Only a
  name's first 32 characters count (`parsename` keeps `maxidlen` of
  them, `MAXIDLEN` by default, for labels, `SET`s and `-D` alike;
  `SYMLEN` lowers it, to 6 at least, and a09 doesn't reset it between
  its passes). The dialect does the same (issue #89): a use spelled
  otherwise than its definition is written as the definition is, with
  a warning, as the asmb dialect does for ASMB's 6 characters; two
  definitions a09 takes as one name are an error, and a `SYMLEN` below
  32 is an error too. The sources write each name in one case; only
  `if`, `else`, `endif` and `set` are in lower case.
- Numbers `$` hex, `%` binary (16 bits), `@` octal, decimal; `'c`
  with its closing quote optional; `*`.
- Expressions with C's precedence, from the highest: unary `+ - ! ~`;
  `* / %`; `+ -`; `<< >>`; `< <= > >=`; `= == !=`; `&`; `^`; `|`.
  ca65's differs (`&`, `^` and the shifts are with `*`; the comparisons
  below `+`), so the translation adds parentheses where they group
  differently, as the `as9` dialect does for as9's left-to-right
  order. The sources use parentheses, `*`, `/`, `%`, unary `-`, and
  `<` and `>` as comparisons in `if`.
- Directives the sources use: `ORG`, `EQU`, `SET` (twice, in
  `disk.asm`), `RMB`, `FCB` (values and `"strings"`), `FDB`, `FCC` (one
  string, any delimiter), `FCS` (as `FCC`, with the last character's
  high bit set: in a09 1.68, not 1.61; 157 uses),
  `SETDP`, `END`, and
  `if` ... `else` ... `endif` (85 blocks, all `if NAME<N` or `if
  NAME>N`). a09 has more (macros, `INCLUDE`, `DUP`, `IFC`, `IFD`,
  relocating mode, TSC and GNU syntax options) that the sources don't
  use.
- `END` ends the assembly, wherever it is: with `cocodefs.asm`,
  `bas.asm` and `extbas.asm` read as one, a09 1.68 stops at `bas.asm`'s
  `END` and makes Color BASIC alone. In the sources it is each file's
  last line, when it is there at all.
- Stock a09's `-D` (1.61 and 1.68) defines nothing a source can use
  ("Undefined label" for `if FOO<4` with `-DFOO=3`; its help says it is
  for TSC's parameters). `coco_roms`' copy reads it as the Makefile
  needs; with stock a09, a file of `EQU`s read first does the same.
- Values cut down: `FCB` keeps a value's low byte and `FDB` its low
  16 bits, without a word, as as9 does.
- Sizes: an operand whose value isn't known in the first pass (a
  forward reference) gets the larger form, as in as9; a known address
  in the direct page (`SETDP`, 0 by default) is direct. A known
  offset of 0 written as an offset (`0,X`) is a 5-bit offset of 0, not
  `,X` (`coco_roms`' copy marks this as its change, "to assemble the
  basic roms bit-for-bit"; a09 1.61 does it too: `LDA 0,X` is `A6
  00`). ca69 makes `0,x` into `,x` unless forced (`<<0,x`).
- `>` forces extended addressing (1,369 operands start with it); `<`
  isn't used as a prefix.

**The plan.**

- A new dialect, `a09`, in `src/tr69/a09.c` beside `as9.c`, sharing
  `tr69.c` (the text, symbols, ORG blocks and linker configuration) and
  whatever of `as9.c`'s operand reading reads a09's operands alike,
  which task 1 moves to a file both use. Names with `.` become `_`, as
  in the `as9` dialect. The translation starts with `.case -`, so that
  ca69 reads names as a09 does.
- **Versions** (question 1): `tr69 -D NAME=VALUE` (and `ca69 --dialect
  a09 -D`, which passes its `-D`s to the translation too) gives the
  values a09's `-D` would. The translation has the lines of the
  branches taken, and those of the others as comments, so it is one
  version's, exact, with the whole source still in it.
- **Several files** (question 2): read as one source, as a09 reads its
  command line, with `END` ending its own file only. So
  `tr69 --dialect a09 -D VERBAS=20 -D VEREXTBAS=11 cocodefs.asm bas.asm
  extbas.asm` translates the three, and one link writes both ROMs.
- **Out of scope** (question 4): a09's features the sources don't use
  are errors that name the feature ("a09's MACRO isn't supported").
- **Tests**: `tests/a09/`, small a09 sources with the S-records a09
  makes from them, compared as `tests/as9/` are (`tools/a09ref.py`,
  like `as9ref.py`, with the reference a09 of question 3).
- **Acceptance**: `tools/cocorom_check.py` builds the 14 images from
  `../coco_roms` with `tr69` (and the single-file ones with `ca69
  --dialect a09` too), assembles and links them with a configuration
  for ROM images, and compares each with the Makefile's SHA-1 (the CoCo
  3's two 32K images are three ROMs end to end).

**Tasks** (estimates in lines of non-test source):

| Task | Work | Estimate |
|---|---|---|
| 1 | The dialect's text: lines, names, numbers, expressions by a09's precedence, the directives, `-D` and conditionals, several files and `END`; what the dialects share moved to a file of its own; `tests/a09/` and `tools/a09ref.py`. | 700 |
| 2 | Operands and sizes as a09 chooses them: forward references, the direct page and `SETDP`, `0,X`, `>`; values cut down; `ca69 --dialect a09` and its `-D`; `--help`, the man pages and the `tr69` chapter, with what the dialect leaves out of a09. | 350 |
| 3 | Acceptance: `tools/cocorom_check.py`, the 14 images against their SHA-1s. Milestone 11 done when the chapter is too. | 250 of Python |
| 4 | Getting started: Extended BASIC on the CoCo, built with `tr69` and `ld69` and run under XRoar (`brew install xroar`, 1.13.1 checked), with its configuration under `docs/manual/examples/`. | 250 of Markdown |

**Done when** each ROM version builds from `coco_roms`' sources
through `tr69 --dialect a09` and ld69 to the original's SHA-1, and
Extended Color BASIC with Color BASIC runs under XRoar as the
getting-started chapter says.

**Questions** (a proposal for each; all four settled by the user, as
proposed, after #76 merged):

1. **Versions: one translation per version, or one for all?**
   (Decided: one translation per version.) Proposed: per version, from `-D`, as above. Exact by construction:
   which names a line uses before they are defined, and so its sizes,
   can differ between versions. The alternative keeps `.if` in the
   translation and leaves the values to `ca69 -D`, one translation for
   every version, but then each line's sizes must be right for every
   version, which a09 never had to make them.
2. **Symbols between ROMs.** (Decided: as proposed.) Proposed: read
   the sources as one, with
   `END` ending its own file (a09 ends the assembly there; the
   sources' `END`s are their last lines, so nothing is lost). The
   alternatives: a file of symbols as a09's `-Y` writes (from a link's
   label file, which has no constants that weren't exported), or
   modules that export and import (the sizes of operands using imported
   names are then decided without their values, so they may differ
   from a09's).
3. **The reference a09.** (Decided: a09 1.68, installed.) Proposed:
   the stock a09 1.68 (Hermann
   Seib's, GPL), installed on the main workstation as `a09-1_68` (with
   `a09` a link to it; 1.61 is `a09-1_61`), for `tests/a09/`. It builds all 14 images to their
   SHA-1s (checked 2026-11-25), given `coco_roms`' symbol files and the
   versions as `EQU`s; and reading `cocodefs.asm` instead of its symbol
   file gives Color BASIC 1.3's SHA-1 too, as question 2's proposal
   assumes. The alternative is `coco_roms`' own `a09.c`, built beside
   it (`cc -w -o a09 a09.c`), which has `-Y` and the Makefile's `-D`,
   but is code without a license.
4. **Scope.** (Decided: as proposed, with the gaps documented.)
   Proposed: what the CoCo sources use, plus a09's syntax around it
   (all its operators, numbers and comments), with its macros,
   `INCLUDE`, `DUP`, `IFC`/`IFD`, `PHASE`, relocating mode and TSC and
   GNU options left out as errors. Each could come later if a source
   needs it. The user added: the manual's chapter on `tr69` lists what
   the `a09` dialect leaves out of a09 (task 2), as it describes what
   the `as9` dialect does.

### The a09 dialect's text as built (milestone 11, task 1)

- **`src/tr69/a09.c`**, beside `as9.c`. What the two read alike moved
  to `tr69.c`: a source line (`TrLine`, `tr_at`) and walking each
  file's lines (`tr_each_line`, which stops a file when the dialect says
  so, for `END`). Their operand reading isn't shared: `as9.c`'s is full
  of as9's quirks and messages, and a09's scanner differs (decided
  while building).
- **Two passes.** The first follows the conditionals (from `-D` and the
  `EQU`s and `SET`s before each `if`), so it knows which lines this
  version assembles, which names they define and how often (for
  `SET`), and the column for tr69's own lines. The second translates
  them: the lines a09 skips, and the `if`, `else` and `endif` lines,
  become comments (with `;` in the first column where the line starts
  with a blank, so the rest keeps its columns). An `if` whose value
  tr69 can't work out is an error.
- **Names** are written as in the source, with `.` after the first
  character as `_` (the `as9` dialect's renaming), and the translation
  starts with `.case -`, so ca69 folds case as a09 does. `-D`'s names
  are defined first, `NAME = VALUE ; from -D`.
- **Expressions** are read by a09's precedence and written with
  parentheses where ca65 groups otherwise; `%` is `.mod`, `!=` is
  `<>`, `==` is `=`, unary `!` is `(!x)`, octal is written in hex, and
  a binary number keeps 16 bits, as a09's `short` does. a09 skips
  blanks before an operator, so an operator after blanks continues an
  expression; the CoCo sources write `;` before every comment.
- **Directives**: `ORG`, `EQU`, `SET` (`=` when the name is set once in
  this version, as `disk.asm`'s two `SET`s in an `if`/`else` are, and
  `.set` when more), `RMB`, `RZB`, `FILL`, `FCB` (with strings), `FDB`
  and `FCW`, `FCC`, `FCS` (the last byte's high bit set), `SETDP`,
  `END` (a comment, after which the rest of its file is too), and the
  listing's (`NAM`, `OPT`, ...) as comments. The others a09 has are
  errors that name them (question 4), as are its local labels (`1B`).
- **Addresses**: tr69 knows the address after an `ORG` as far as lines
  that only reserve space (`RMB` and the like), so names given to
  addresses that way (`cocodefs.asm`'s `DOSBAS`) have values an `ORG`
  can use (`supbas.asm`'s `ORG DOSBAS`). Anything it doesn't size makes
  the address unknown until the next `ORG`.
- **Sizes**, which the plan had in task 2, came in here, since without
  them no ROM matched: a name defined later gets `>` (a09 isn't
  "certain" of it, the same rule as as9's); a known offset of 0 is
  `<<0,R` (5 bits), or `[<0,R]` indirect (8 bits), where ca69 would
  write no offset; and `SETDP` is a comment, with tr69 forcing `<` or
  `>` where a09's page chooses otherwise than ca69's page 0. ca69's
  `.setdp` wouldn't do: under it, ca69 rejects a forced direct address
  outside the page, which a09 takes, keeping its low byte. Values a09
  cuts down get `.lobyte()` or `.loword()`.
- **Two a09 bugs**, found writing `tests/a09/`: a09 doesn't reset its
  `SETDP` page between its passes, so a direct operand before a later
  `SETDP` phases ("multiple definitions" of the labels after it); and a
  forward `,PCR` phases too. The CoCo sources do neither; the tests
  avoid them (`tests/a09/README.md`).
- **The command line**: `tr69 -D NAME[=VALUE]` (and `--define`, which
  tests need, since cmake takes `-D`), for the a09 dialect only; the
  dialect lists in the messages and `--help` of both tools; a dialect's
  features in messages (`tr69_features_note`: a09 has none).
- **Tests**: `tests/a09/` (expressions, data, conditionals with `; -D`
  lines, instructions, `SETDP`) against a09 1.68's S-records
  (`tools/a09ref.py`, `-DCA69_A09_CHECK=ON` for its targets), both
  ways; `tr69_a09_*` (a two-file translation with `END`, that it
  assembles, the messages).
- **The acceptance, early**: with a scratch script (not committed),
  all 14 images build through `tr69 --dialect a09`, ca69 and ld69 to
  their SHA-1s, Super Extended BASIC and the CoCo 3's included. Task 3
  makes that script the developer tool.
- The tr69 and ca69 chapters, man pages and `--help` name the `a09`
  dialect and `tr69 -D`; task 2 adds its full description and gaps.
- Size: about 1,300 lines of non-test source in `a09.c` (counting
  neither comments nor blank lines) and 150 elsewhere (estimate 700,
  which left the sizes to task 2), and 145 of Python.

### The a09 dialect in ca69 and the manual (milestone 11, task 2)

- **`ca69 --dialect a09 -D NAME=VALUE`**: with the a09 dialect, ca69's
  `-D` values go to the translation (`Tr69Options.defines`), which
  defines them (`NAME = VALUE ; from -D`); the assembler doesn't
  define them again, which would be a second definition. With `as9`,
  `-D` defines constants for the assembler, as before. `--help` says
  so.
- **Tests**: every `tests/a09/` source now runs through `ca69
  --dialect` too, with its `-D` values: `a09_dialect_NAME_assemble`
  runs ca69 directly (cmake -P would take `-D`), as a fixture for
  `a09_dialect_NAME`, which links and compares.
- **The manual**: the `tr69` chapter gains "The a09 dialect": versions
  from `-D` (with `greet.asm`, its translation for `-D VER=2` tested by
  `manual_tr69_greet`, and checked by hand to give a09 1.68's bytes),
  several files and `END`, what the translation does (names and
  `.case -`, precedence, directives, sizes, values cut down, `ORG`),
  and what it leaves out of a09, as the user asked in settling question
  4; and how the `a09` dialect is checked. "Running ca69", "Legacy
  dialects" and `ca69`'s man page say what `-D` does with `--dialect
  a09`.
- Size: about 20 lines of non-test source, 110 of Markdown, and 30 of
  tests.

### The acceptance check as built (milestone 11, task 3)

- **`tools/cocorom_check.py`** builds the 14 images from a checkout
  of `coco_roms` (`../coco_roms`, commit 3bce10f) in ten builds: Color
  BASIC 1.0 to 1.3 (`cocodefs.asm` and `bas.asm`), Extended BASIC 1.0
  and 1.1 (with Color BASIC 2.0 before it), Disk BASIC 1.0 and 1.1
  (with Color and Extended BASIC 2.0), and the CoCo 3's, NTSC and PAL
  (Color, Extended and Super Extended BASIC 2.0). Each build's files
  are read as one source with the versions from `-D`, as question 2
  settled, and the ROMs below the one built are at 2.0, as the
  Makefile's symbol files are. Each image is compared with the
  Makefile's SHA-1.
- **Both ways**: `tr69` on the files, then `ca69`; and `ca69
  --dialect a09` on the files written end to end as one, since `ca69`
  takes one file. The plan had `ca69 --dialect` only for "the
  single-file ones", but every build has at least two files
  (`cocodefs.asm` first). Written end to end, `bas.asm`'s last line,
  `END`, would end the whole source, so the check leaves out an `END`
  that is a file's last line, in every file but the last (decided
  while building).
- **A configuration for ROM images**, written by the check from the
  one the translation writes: each segment that makes bytes, at a
  ROM's address, goes to a memory area of the ROM's size (8K; 16K for
  Super Extended BASIC), `fill = yes`, written as `NAME.rom`; the
  others go to no file. The CoCo 3's 32K images are a second link of
  the same object, the three ROMs in one memory area from $8000,
  rather than the Makefile's `cat` of the three.
- `--out DIR` keeps the images `tr69`'s way makes, for XRoar in task
  4. A changed byte in `bas.asm` fails the builds that use it, with
  the SHA-1 that the image has and the one it should have. All ten
  builds take under two seconds on the main workstation.
- Size: 260 lines of Python (estimate 250).

### Getting started on the CoCo as built (milestone 11, task 4)

- **The chapter**, "Extended BASIC on the CoCo"
  (`docs/manual/src/start-coco.md`), builds the CoCo 2's pair, Color
  BASIC 1.3 and Extended Color BASIC 1.1, from one translation
  (`-D VERBAS=13 -D VEREXTBAS=11`; both match their SHA-1s, though the
  Makefile builds Extended BASIC against 2.0's symbols), assembles it,
  links it with `docs/manual/examples/coco/coco.cfg` (each ROM a
  memory area of its own, a binary file, `fill = yes`; the segments
  that make no bytes to no file), and runs it with `xroar -machine
  coco2bus -bas bas13.rom -extbas extbas11.rom`. Other versions,
  Disk BASIC and the CoCo 3 are a paragraph. None of the ROMs' code is
  quoted, since `coco_roms` has no license.
- **Checked under XRoar 1.13.1** (installed by the user), headless:
  `xroar -ui null -ao null -no-ratelimit ... -type '...' -trap
  pc=0xa171 -trap-range 1- -trap-snap s.sna -timeout 8` (`$A171` is
  Color BASIC's wait for a key, so the last snapshot is the screen once
  BASIC waits for input), and the text screen read from the snapshot's
  RAM (`$0400`, 32 by 16, at offset 1243 of the file for this machine
  and these ROMs; characters `$40`-`$5F` as they are, `$60`-`$7F` less
  `$40`). The banner, `PRINT HEX$(49152)+"!",2+2` and a three-line
  `FOR` loop give what the chapter shows; with `-no-extbas` the `HEX$`
  line gives `?FC ERROR`, as it says. XRoar names the linked images,
  by their CRCs, as Tandy's Colour BASIC 1.3 and Extended Colour BASIC
  1.1.
- **The test**: `manual_start_coco` links a stand-in for the three
  sources (`tests/data/coco/standin.asm`, the same four `ORG` blocks)
  with the chapter's `coco.cfg`, and compares the two images' SHA-1s;
  `tools/cocorom_check.py` builds the real ones.
- The introduction and the `tr69` chapter's "Several files" link to
  the chapter.
- Size: 150 lines of Markdown (estimate 250).

### The asmb dialect (milestone 12)

Planned 2026-11-27, at the user's request: a third dialect for `tr69`
and `ca69 --dialect`, for sources written for TSC's 6809 assembler
under FLEX (`ASMB`), the "later candidate" milestone 7 named. The
manual is `reference/flex_assembler.pdf` (the same file as
`reference/TSC-Flex9.pdf`: TSC's "FLEX Assembler", 1979, scanned in
1997). The user offered flexemu's `src/tools/cputest.txt` as a test
case.

**The sources.** flexemu (`github.com/aladur/flexemu`, GPL-2.0, read
2026-11-27) has, besides `cputest.txt` (W. Schwotzer's 6809 CPU
validation, 1,782 lines), FLEX disk images in `disks/`:

- `source.dsk` holds 35 sources (`.TXT` and `.ASM`), 28 of them with
  the `.CMD` binary built from them, `CPUTEST.TXT` (identical to
  `cputest.txt`) and `CPUTEST.CMD` among them: a corpus with images
  to compare, as `ExBasROM.asm` and `coco_roms` were. Three
  (`EULER.TXT`, `PI.TXT`, `SQROOT.TXT`) use macros, with parameters
  inside names (`STX &1ANF`) and `IFC`; most use `IF`/`ERR`, `SET`,
  `SETDP` and `OPT`. Which assembler built each `.CMD` isn't
  recorded, so the reference builds them again (below). (Checked
  2026-11-27, once flexemu was installed: ASMB in flexemu makes
  `CPUTEST.CMD` from `cputest.txt` byte for byte, transfer address
  $8100 included.)
- `system.dsk` holds FLEX and `ASEMB.CMD`, which is TSC's assembler
  (its messages are the manual's, "ILLOGICAL FORCING IGNORED" and
  all). `doc/` has `asmb.pdf`, and the manuals of TSC's relocating
  (`relasmb.pdf`) and cross (`crasmb.pdf`) assemblers, later dialects
  this milestone leaves out.
- flexemu runs without its window (`-t`, terminal only, on Unix-like
  systems, given a terminal: `script` gives it one), with a disk
  image as drive 1 (`dsktool` makes one and copies files in and out;
  a host directory as the drive fails in ASMB) and a startup command
  that ends with `EXIT` (`-C "..."`): the real ASMB can run from a
  script, as `a09ref.py` runs a09 (checked 2026-11-27; `CLAUDE.md`
  has the commands).

None of it is copied here: flexemu is GPL-2.0, and the disks hold
TSC's programs. A developer tool reads a checkout beside this one
(`../flexemu`), as `tools/tr69check.py` and `coco_roms` are read.

**Why not a09 as the reference.** a09 1.68 has a TSC mode (`-OTSC`),
but it isn't ASMB: checked 2026-11-27, it keeps C's precedence
(`2+3<<1` is 10, where the manual's order gives 8), makes 1 of a
relation (the manual: all ones), keeps names past 6 characters, and of
the 28 corpus images it builds 13 as their `.CMD`s; 8 sources don't
assemble. In `cputest.txt`, `LDD EXTREG-$8000,X` (an offset of 0) is
`EC 84` (`,X`) in `CPUTEST.CMD` and `EC 00` in a09; `LEAY
[EXTREG-$8000,X]` is `31 94` against a09's `31 98 00`, the byte by
which a09's image is longer.

**What ASMB does** (from the manual; each point checked with ASMB
itself in task 1, whose findings, under "ld69's FLEX binaries and ASMB
checked (milestone 12, task 1)", correct and add to these):

- Lines: a label in column 1 (else a blank there), no colon; a line
  starting with `*`, or empty, is a comment. Fields are separated by
  blanks, and the operand has none (but in strings), so the comment is
  whatever follows the operand: no `;` is needed (`cputest.txt`
  writes one anyway, which is then comment).
- Names: letters, digits and `_`, starting with a letter (or `_`,
  which ASMB takes, task 2 found);
  **case-sensitive**, and **only the first 6 characters count**
  (`LONGLABEL` and `LONGLA` are one name). Mnemonics, directives and
  registers are case-insensitive.
- Numbers `$` hex, `%` binary, `@` octal, decimal; `'c`; `*`. All
  arithmetic is 16-bit.
- Expressions, from the highest precedence: parentheses; unary `+ -`;
  `<< >>`; `* /`; binary `+ -`; the relations `= <> < > <= >=`, true
  being $FFFF; `!` (NOT, of all 16 bits); `&` and `|`, together, left
  to right. ca65's order differs at almost every level, so the
  translation adds parentheses where it groups differently, as the
  other dialects do, writes a relation so that true is $FFFF
  (`((a<b)*$FFFF)`), and `!` as `~` kept to 16 bits.
- Directives: `ORG`, `END [address]` (the transfer address), `RMB`,
  `FCB`, `FDB`, `FCC` (with ASMB's extension: strings and values
  mixed, `FCC 'TEXT',$D,$A`, a value starting with a letter, digit or
  `$`, anything else being a string's delimiter), `EQU`, `SET`, `REG`
  (a register list's postbyte, for `PSHS #NAME`), `SETDP [page]`
  (without a page, no direct addressing at all), `ERR`, `RPT n` (the
  next line, n times), `LIB` (an included file, whose `END` is
  ignored), and the listing's `PAG`, `SPC`, `NAM`/`TTL`, `STTL`,
  `OPT`.
- Conditionals: `IF`, `IFN`, `IFC`/`IFNC` (two strings, delimited by
  `'` or `"` or not), `ELSE`, `ENDIF`; in a macro only, the "IF-skip"
  forms (`IF expr,n`, skipping n lines forwards or backwards, which
  makes loops with `SET`).
- Macros: `MACRO` (the name in the label field) ... `ENDM`; parameters
  are text, `&1` to `&9` anywhere in a line (in names, strings,
  comments, even the mnemonic), `&0` the call's label, `\&` a literal
  `&`; `EXITM`; `DUP n` ... `ENDD` in a macro; definitions inside
  macros; a macro may replace a mnemonic. Command-line parameters `&A`,
  `&B`, `&C` are substituted the same way into every line read.
- Instructions: the 6809's, plus 6800 forms (`LDA A`, `LDAA`, `ORAB`,
  `PSH A`, `CPX`), 6800 instructions it simulates (`ABA`, `CBA`, `CLC`,
  `INX`, `TAB`, `TSX`, `WAI`, ...), 6801 ones (`ASLD`, `LSRD`,
  `PSHX`, `PULX`, `LDAD`, `STAD`) and conveniences (`BEC`, `BES`,
  `CLF`, `CLZ`, `SEF`, `SEZ`). What each simulation assembles to is
  to be read from ASMB.
- Sizes: two passes, so presumably a forward reference is extended
  (or a 16-bit offset), as in as9 and a09; `<` and `>` force direct or
  extended, and 8- or 16-bit `,PCR` offsets (`LDA <REG81,PCR` in
  `cputest.txt`); `0,X+` and `0,-U` are accepted as `,X+` and `,-U`;
  an offset of 0 is `,R` (the evidence above). To be checked.
- Output: a FLEX binary (`.CMD`/`.BIN`: records of `$02`, address,
  length and bytes, and `$16` with the transfer address), or
  S-records.

**The plan.**

- A new dialect, `asmb` (question 5), in `src/tr69/asmb.c`, sharing
  `tr69.c` as `a09.c` does, and reading names, numbers and operands
  in its own way, as `a09.c` does.
- **Names** (question 3): case kept (no `.case -`), and each written
  in full, as in the source. Where two spellings share their first 6
  characters (`BUFFER1` and `BUFFER2`, or `LONGLABEL` and `LONGLA`),
  which ASMB takes as one name, tr69 reports an error naming both,
  rather than translate a source whose meaning differs in ca69.
  (Revised in task 2, below: a use spelled otherwise than its
  definition is written as the definition is, with a warning.)
- **Macros are expanded by tr69** (question 2): the translation has
  each expansion's lines, with the definition and the call as
  comments, so `&1` inside names, IF-skip loops and `DUP` give exactly
  ASMB's lines. tr69 then needs the values of what macros test (`SET`
  counters, `IFC` strings), as the `a09` dialect works out its `if`s;
  one it can't work out is an error.
- **Conditionals outside macros**: as in the `a09` dialect, tr69
  follows those it can work out, leaving the other branch as comments;
  one that depends on an address it doesn't know (`cputest.txt`'s `IF
  *>$BFFF` around `ERR PROGRAM TOO LONG`) becomes ca69's `.if` with
  `.error`, when its lines define nothing tr69 needs.
- **Command-line parameters**: `tr69 -D A=TEXT` (and `ca69 --dialect
  asmb -D`) give `&A`, `&B` and `&C`, as a09's `-D` advises for TSC
  compatibility.
- **The simulated instructions** become the 6809 instructions ASMB
  assembles them to, with the original as a comment.
- **`END address`** names the transfer address: the translation keeps
  it as a symbol, and `--ld-config`'s comment says to link with `-e`
  (ld69's entry point, milestone 9).
- **ld69 writes FLEX binaries** (question 4): `format = flex` in
  `FILES`, records of up to 255 bytes for each run of initialized
  bytes, and the `-e` entry point as the transfer address. Images
  are compared as memory and transfer address (a new
  `tests/support/flex_compare`, as `srec_compare` compares
  S-records), not record by record: `CPUTEST.CMD`'s records are 196
  bytes long, which ld69 needn't copy. `od69` is not affected.
- **Out of scope**: RELASMB's and CRASMB's additions (relocation,
  `GLOBAL`/`EXTERN`, sections), and the listing's options, which are
  comments. Each an error that names it, as in the `a09` dialect.
- **Tests**: `tests/asmb/`, small ASMB sources with the FLEX binaries
  ASMB makes from them (`tools/asmbref.py`, which runs
  ASMB in the installed flexemu, with the test's source on a disk
  image as drive 1; question 1), compared through `tr69` and through `ca69 --dialect`,
  as `tests/a09/` are.
- **Acceptance**: `tools/flexcheck.py` translates `cputest.txt` and
  every corpus source on `source.dsk`, assembles and links each to a
  FLEX binary, and compares it with what ASMB makes from the same
  source (and reports where that differs from the disk's `.CMD`).
  And ld69's `CPUTEST.CMD` runs in flexemu and prints "All Tests
  succeded".

**Tasks** (estimates in lines of non-test source):

| Task | Work | Estimate |
|---|---|---|
| 1 | ld69's FLEX binary output (`format = flex`, the entry point as transfer address), its comparison in tests, the manual; `tools/asmbref.py` and the first `tests/asmb/` sources, written to settle the "to be checked" points above against ASMB. | 300, and 200 of Python |
| 2 | The dialect's text: lines, names (an error where two share their first 6 characters), numbers, expressions by ASMB's precedence in 16 bits, the directives, `LIB`, conditionals (`IF`, `IFN`, `IFC`, `IFNC`), `&A`–`&C` from `-D`, `END`'s transfer address. (With `RPT`, and the 6809's instructions in their plain forms; see "as built".) | 900 |
| 3 | Instructions and sizes as ASMB makes them: forward references, `SETDP` (and none), `<` and `>`, offsets of 0, the 6800, 6801 and convenience mnemonics, values cut down. | 500 |
| 4 | Macros, expanded by tr69: `MACRO`/`ENDM`, `&0`–`&9` and `\&`, `EXITM`, `DUP`/`ENDD`, IF-skip, definitions inside macros, macros replacing mnemonics. | 500 |
| 5 | `ca69 --dialect asmb` and its `-D`; the `tr69` chapter's description of the dialect, with what it leaves out of ASMB, and the man pages; `tools/flexcheck.py`, the acceptance. Milestone 12 done. | 100, 150 of Markdown and 250 of Python |

**Done when** `cputest.txt` and each source on flexemu's `source.dsk`
translate, assemble and link to the FLEX binary ASMB makes from them,
and ld69's `CPUTEST.CMD` passes its own tests in flexemu.

**Questions** (a proposal for each; settled by the user 2026-11-27,
before the plan's PR: all as proposed but question 3, where the user
chose the alternative):

1. **The reference assembler.** (Decided: as proposed.) Proposed: TSC's ASMB itself
   (`ASEMB.CMD` on flexemu's `system.dsk`), run in flexemu in terminal
   mode, which means building flexemu on the main workstation (CMake
   and Qt from Homebrew; its CI builds on macOS) and checking it out
   at `../flexemu`. A developer tool, like as9 and a09: the build and
   the regular tests never need it. The alternatives: a small FLEX of
   our own on usim (the FLEX calls ASMB makes, served from the host,
   as mk2emu does for the Mk2), which avoids Qt but is a program of
   its own to get right; or a09's TSC mode, which is shown above not
   to be ASMB.
2. **Macros: expanded by tr69, or translated to ca65's `.macro`?**
   (Decided: expanded.) Proposed: expanded, as above. Exact by construction, and the only
   way to give IF-skip loops and `&1` inside names their meaning. The
   alternative keeps them as `.macro` where they fit (parameters used
   only as whole operands), which reads better, and expands only the
   rest; two ways to check instead of one.
3. **Names past 6 characters.** (Decided: the alternative, each
   spelling kept, with an error where two would be one name in ASMB;
   see "Names" above. Revised by the user in task 2, 2026-11-28, since
   flexemu's `rcvfile.txt` defines `TPARIT` and uses it as `TPARITY`,
   and ASMB builds its `.CMD` from that: a use is written as its
   definition is spelled, with a warning, and two definitions are the
   error.) Proposed: one symbol per first 6
   characters, written as tr69 first reads it, as above (exact: in
   ASMB, `BUFFER1` and `BUFFER2` are one name, and defining both is
   "multiply defined"). The alternative keeps each spelling, and
   errors where two spellings would be one name in ASMB.
4. **FLEX binaries from ld69.** (Decided: as proposed.) Proposed: `format = flex`, ld69's own
   (ld65 has nothing like it), so the acceptance compares binaries
   and the output loads under FLEX. The alternative is to compare
   images from S-records, as for as9 and a09, and convert with
   flexemu's `bin2s19`-style tools when a `.CMD` is wanted.
5. **The dialect's name.** (Decided: `asmb`.) Proposed: `asmb`, the assembler's command,
   as `as9` and `a09` are named; `relasmb` would be the relocating
   one, if it ever comes. The alternative is `tsc` (a09's name for
   the mode) or `flex`.

### ld69's FLEX binaries and ASMB checked (milestone 12, task 1)

- **`format = flex`** in ld69's `FILES`: for each run of initialized
  bytes, records of `$02`, the address, a count and up to 255 bytes
  (flexemu's own writer's length; ASMB writes 196), nothing for gaps,
  uninitialized bytes or `fill = yes` padding, and with `-e` the
  transfer address, `$16` and the address, last. No padding to a
  sector. `--help`, the man page and the manual's chapters on outputs,
  the configuration, options and the differences from ld65 say so.
- **`image_compare`** (`tests/support/`) is `srec_compare` renamed
  and taught FLEX binaries: either file may be S-records or a FLEX
  binary (by its first byte), compared as memory, and when both are
  FLEX binaries, their transfer addresses too. A FLEX binary's zeros
  (the end of its last sector) are skipped, as FLEX's loader does.
- **Tests**: `test_link` (records split at 255, gaps, the transfer
  address and none), `test_config`; `ld69_link_flex` and
  `ld69_link_entry_flex` (`hex.s` as `hex.cmd`, checked by hand and
  with flexemu's `flex2hex` against `hex.srec`), and
  `ld69_link_flex_asmb`: `tests/link/flex.s` is `flex.asm` in ca69's
  syntax, and its binary must hold the memory and transfer address of
  `flex.cmd`, which ASMB made from `flex.asm`.
- **`tools/asmbref.py`** runs ASMB in flexemu (`CLAUDE.md` has the
  commands it uses): `update` and `check` for `NAME.asm` and
  `NAME.cmd`, as `a09ref.py`, and `list`, which prints ASMB's listing
  of a source; `-DCA69_ASMB_CHECK=ON` gives `asmbref-check` and
  `asmbref-update` targets. A run takes about a second. It makes
  flexemu's shipped `CPUTEST.CMD` from `cputest.txt` byte for byte.
- **`tests/asmb/`**: the first four sources and their binaries
  (`expr`, `insn`, `m6800`, `data`), written from the probes below;
  ctest runs them once the dialect exists (task 2).

**ASMB, as checked** (with `asmbref.py list`; these settle the points
above marked as the manual's):

- **Precedence** is the manual's: `2+3<<1` is 8, `2*3<<1` and `1<<2*3`
  are 12, `10>5+6` is 0; `&` and `|` are one level, left to right
  (`1|2&4` is 0). `!` is below the relations and the arithmetic:
  `!1+1` is `!(2)`, `!1=1` is `!(1=1)`.
- **16 bits, unsigned**: `/` and `>>` are unsigned (`-7/2` is $7FFC,
  `-1>>1` $7FFF), and so are the relations (`-1<1` is false, `1<-1`
  true); results wrap (`$FFFF+2` is 1, `300*300` $5F90); `x/0` is
  $FFFF. A relation is $FFFF or 0; `!` complements all 16 bits (`!5`
  is $FFFA).
- **Unary operators**: one `+` or `-` before a term, and `!` before
  one of them; `--1` and `-!0` are errors, `!-1` is 0.
- **Terms**: `'c` is the character, `''` is `'`, a `'` that ends the
  operand is $0D (the end of the line), and `'AB` an error; `%`
  alone is 0; hex digits in either case.
- **`*` in a data list** is the statement's address for every value
  (`FDB *,*` at $200A is `200A 200A`), where ca69's is each value's
  own: the translation names the statement's address instead. In an
  `RPT` each repetition is a statement of its own.
- **Names**: only the first 6 characters count (`LONGLA` is
  `LONGLABEL`), and case does (`abc` and `ABC`), as the manual says.
- **Values cut down**: `FCB` and `FDB` keep the low 8 or 16 bits
  without a word; an immediate operand cut down, and `<` before an
  address outside the page (keeping its low byte), give warnings.
- **Sizes**: a name defined later makes an address extended, an offset
  16 bits and a `,PCR` 16 bits, even when its value is 0
  (`ZERO,X` is `89 0000`); a known offset is none for 0 (`0,X` and
  `[0,X]` are `,X` and `[,X]`, as `CPUTEST.CMD` showed), else 5, 8 or
  16 bits; a known `,PCR` that fits is 8 bits; `<` and `>` force 8 or
  16 bits (`<0,X` is `88 00`); `0,X+`, `0,X++` and `0,-X` are `,X+`,
  `,X++` and `,-X`; `5,PC` is an 8-bit offset. `SETDP $30` makes
  $30xx direct; `SETDP` without a page makes every address extended,
  `<` included (no warning).
- **The simulated instructions**: `ABA`, `CBA`, `SBA` are `PSHS B`
  then `ADDA`, `CMPA` or `SUBA ,S+`; `CLC`, `CLI`, `CLV`, `CLF`, `CLZ`
  `ANDCC #$FE`, `#$EF`, `#$FD`, `#$BF`, `#$FB`; `SEC`, `SEI`, `SEV`,
  `SEF`, `SEZ` `ORCC #$01`, `#$10`, `#$02`, `#$40`, `#$04`; `DES`,
  `INS`, `DEX`, `INX` `LEAS -1,S`, `LEAS 1,S`, `LEAX -1,X`, `LEAX
  1,X`; `TAB` and `TBA` `TFR A,B` or `TFR B,A` then `TSTA`; `TAP`,
  `TPA`, `TSX`, `TXS` `TFR A,CC`, `CC,A`, `S,X`, `X,S`; `WAI` `CWAI
  #$FF`; `ASLD` `ASLB` then `ROLA`; `LSRD` `LSRA` then `RORB`; `PSHX`
  and `PULX` `PSHS X` and `PULS X`; `LDAD` and `STAD` `LDD` and `STD`;
  `BEC`, `BES` (and long) `BCC`, `BCS`; `PSHA` and the like, `PSH A`,
  `LDAA`, `LDA A`, `ORAB`, `CPX` and the like, the 6809's own.
- **`REG`** gives $DD in the high byte and the postbyte in the low
  (`A,B,Y,U,DP` is $DD6E), so the translation equates that value.
- **Data and conditionals**: `FCC`'s strings and values mix as the
  manual says (a value may name a later symbol); a doubled delimiter
  doesn't stand for itself (`'it''s'` is an error); `IFC` compares
  strings, delimited or not, and two empty ones are equal; lines after
  `END` aren't read.
- Size: about 35 lines of non-test source in ld69, `image_compare`
  234 lines to `srec_compare`'s 149, 190 of Python, and 25 of Markdown
  in the manual (estimate 300, and 200 of Python): smaller than
  planned, since ld69's record writer already had the shape.

### The asmb dialect's text as built (milestone 12, task 2)

- **`src/tr69/asmb.c`**, beside `a09.c`, built the same way (two
  passes: the first finds which lines are assembled, what they define
  and how often, and the values `IF`s use; the second translates), with
  its own line reading: `&A`-`&C` substituted into each line, `RPT`'s
  repetitions and `LIB`'s files (`tr_each_line` doesn't do these). The
  configuration tr69 writes is a FLEX binary (`format = flex`).
- **Lines** as ASMB reads them: a label is everything from column 1 to
  a blank, and must be a letter or `_` (which the manual leaves out,
  but ASMB takes, checked), then letters, digits and `_`; no `:`. An
  operand has no blanks, not even in parentheses (ASMB rejects
  `(MAIN / $100)`, checked, so `form68.txt` and `test68.txt` on
  `source.dsk` were made by another assembler), so the comment is what
  follows it; an instruction without an operand takes the rest of the
  line as comment. Errors where ASMB has them: a label on `ORG` or
  `END`, a character right after an operand.
- **Names** (question 3, revised by the user): each symbol is found by
  its first 6 characters and written in its definition's spelling. A
  use spelled otherwise (`TPARITY` for `TPARIT`) is written as the
  definition is, with a warning naming both; a second definition with
  another spelling (`LONGLAB2` after `LONGLABEL`) is an error, as in
  ASMB ("multiply defined").
- **Expressions** are ASMB's, in 16 bits, unsigned. The text keeps
  ca69's value equal to ASMB's in its low 16 bits, and cuts it down
  with `.loword()` where the high bits matter. Before `/`, `>>` and the
  relations, that is wherever the value may be outside $0000-$FFFF, from
  the range each value is known to be in, an address's being
  $0000-$FFFF (so `(LOW-HIGH)/2` is `.loword(LOW-HIGH)/2`). Where a value
  is used, it is where an operator may take it outside 16 bits (`*`,
  `<<`, `~` and negation of an unknown value): an address plus or minus
  a constant is taken to stay in 16 bits, and if it doesn't
  (`HIGH+$7000` for `HIGH` at $9000), ca69 reports the value out of
  range rather than making other bytes. A relation is `(a<b)*$FFFF`, `!`
  is `~`, which takes as its operand all that binds at least as tightly
  as the relations (`1+!0+1` is `1+~(0+1)`, checked), and `x/0` is
  `$FFFF`. A number past 16 bits is written as its low 16, and octal in
  hex; `$` and `@` alone are 0 (checked).
- **Directives**: `ORG`, `EQU`, `SET` (`.set` when set more than once,
  whose value may use `*` but no name defined later), `REG` (`=
  $DDxx`, with the list as a comment), `RMB`, `FCB`, `FDB`, `FCC`
  (strings and values mixed), `RPT` (the next line written again; not
  a conditional, `LIB`, `RPT` or `END`, as ASMB ignores `RPT` before
  those), `ERR` (`.error`), `END` and the listing's directives
  (comments). `END address` is `__TRANSFER = address` and `.export
  __TRANSFER`; the configuration's comment says to link with `-e
  __TRANSFER`. `END` in a file `LIB` reads is ignored (checked), and
  lines after `END` in a file on the command line are comments.
- **`LIB`** reads its file where it is named, in both passes, and up to
  12 deep: the FLEX file spec without its drive, with `.TXT` if it has
  no extension, beside the file that names it, in lower case, as
  written or in upper case (lower case first, so that a file system
  that ignores case finds the name one that doesn't would). Its lines
  keep their own file and line numbers in the line map.
- **`&A`, `&B` and `&C`** are replaced by `tr69 -D A=TEXT` (and `B`,
  `C`), or by nothing if not given; `\&` before one of them is `&`, and
  `\&` before anything else stays as it is, as do `&a` and `&X`
  (checked). Messages give columns in the line so made. `ca69 --dialect
  asmb` reads the dialect already (the dialect table is shared), but
  its `-D` still defines constants, and its messages and `--help`
  still name two dialects, until task 5.
- **Conditionals**: those tr69 can tell are comments, as in the `a09`
  dialect; `IFC` and `IFNC` compare two strings (quoted, or up to a
  blank or comma). An `IF` or `IFN` on a value tr69 can't tell (`*`,
  after code) is emitted for ca69 to test, and its branches may define
  no names. ca69 can't take `*` in a `.if` where instruction sizes are
  still open (`cputest.txt`'s `IF *>$BFFF`), so an emitted `IF` whose
  branches hold only `ERR`s (found in the first pass) makes each `ERR`
  `.assert !(test), error, "..."`, which ca69 checks once addresses are
  settled; any other is `.if`, which works where ca69 knows the
  address there. An `IF` with a count of lines is an error outside a
  macro, as in ASMB.
- **Instructions**, which the tests need, are the 6809's in their plain
  forms here, with operands translated as expressions (immediates and
  data cut down with `.lobyte()` and `.loword()`); sizes, `SETDP`, the
  6800's forms and the simulated instructions are task 3's, and
  `SETDP` and macros are errors until tasks 3 and 4. The check that
  rejects `[address]` for indexed-only instructions (`LEAY [REG161]`,
  in `cputest.txt`) comes after the indirect case here; `a09.c`'s
  order rejects it, a fix for another time.
- **`tr69 -D`** gives `&A`-`&C` with `--dialect asmb` (`Tr69Define.text`),
  and a09's values with `--dialect a09`; the as9 dialect still has none.
  `tools/asmbref.py` reads `* -D NAME=TEXT` lines for ASMB's command
  line, and copies the `.txt` files beside a source onto the disk, for
  `LIB`.
- **Tests**: `tests/asmb/` (`asmb_NAME`): `expr` (with `LONGLA` for
  `LONGLABEL` again, and a name starting with `_`), `data`, `cond`
  (emitted `IF`s, as `.assert` and as `.if`), `lib` (with `libdefs.txt`
  and `libnest.txt`), `params` and `values` (unknown values in 16
  bits), against ASMB's binaries; `tr69_asmb_*` (the line map through
  `LIB`, the configuration, and the messages).
- **The corpus**, as it stands: `cputest.txt` translates, assembles and
  links, and differs from `CPUTEST.CMD` only by instruction sizes (task
  3). Of `source.dsk`'s other sources, the errors left are task 3's
  (`SETDP`, `CLR A` and the like, `CLZ`), task 4's (macros), and the
  two that ASMB doesn't assemble (blanks in parentheses); `intpag.asm`
  isn't a source (binary bytes).
- Size: about 1,800 lines of non-test source in `asmb.c` (counting
  neither comments nor blank lines) and 70 elsewhere (estimate 900: the
  ranges of values, the `.assert`s and the instructions' operands, which
  the tests needed, came in), and 30 of Python.

### The asmb dialect's instructions as built (milestone 12, task 3)

- **Sizes.** tr69 writes a prefix only where ca69 would choose
  otherwise than ASMB: `>` before a name defined later (an address
  extended, an offset or a `,PCR` 16 bits, as ASMB's first pass sizes
  them, even for a value of 0), and before every address after `SETDP`
  without a page (`<` included, which ASMB ignores there). Otherwise
  ca69's choice from the value is ASMB's: a known offset of 0 is none
  (`0,X` and `[0,X]`), then 5, 8 or 16 bits; `<` and `>` as written.
  Offsets are 16 bits, signed, in ASMB (`$FFFF,X` is `-1,X`, 5 bits,
  checked): a known offset of $8000 or more is written less $10000. An
  `EQU` of a name defined later (`LATE EQU FWD`) is sized in ASMB in a
  way of its own (direct, and an 8-bit offset for a value of $10,
  checked); tr69 leaves that to ca69, which no source on `source.dsk`
  needs.
- **`SETDP page`** is ca69's `.setdp page`, under which ca69 makes an
  address it knows to be in the page direct, as ASMB does, including
  addresses after code, which tr69 can't work out (`keytest.asm`'s
  `CLR WASESC`, under `SETDP $C1`). The a09 dialect's way, forcing `<`
  or `>` from tr69's own values, would need every address. A `<`
  before a known address outside the page, which ca69 would reject and
  ASMB takes with a warning, keeping its low byte, is written in the
  page (`<.lobyte($1234)+$C100`), with a warning. `SETDP` without a
  page is a comment, and every address gets `>`.
- **The 6800's forms**: an index register alone is `,R` (`STA X`,
  `LDA [X]`, checked); the accumulator apart (`LDA A #1`, `ADC B $10`,
  `CLR A`, in any case) joins the mnemonic (`LDA B` is `LDB`), and what
  follows it is the operand, or the comment; `PSH A` and `PUL B` are
  `PSHS A` and `PULS B`. The 6800's and 6801's names (`LDAA`, `ORAB`,
  `CPX`, `LDAD`, `STAD`) and `BEC`, `BES`, `LBEC` and `LBES` are written
  as the 6809's. ASMB has no `CLRD`, `CPY` or `CPU` (checked), so they
  are errors, as there.
- **The simulated instructions** are the 6809 instructions task 1 found
  ASMB makes (`ABA` is `PSHS B` then `ADDA ,S+`), one line each, the
  first with the label and the original as a comment.
- **`PSHS #value`** (`#RL` for a `REG`) keeps the value's low byte.
- **The linker configuration**: an `ORG` block that holds neither bytes
  nor reserved space (labels alone: several sources have `PAGE` in
  column 1, a label, before their first `ORG`) is `optional = yes`, as
  ca69 writes no segment for it. Only the asmb dialect marks blocks so;
  the others' output is unchanged.
- **Tests**: `tests/asmb/` all run in ctest now (by glob), `insn` and
  `m6800` included, with `forms` (the 6800's forms, offsets in 16 bits,
  `,PC`) and `setdp` (addresses after code in the page, `<` outside it,
  no page).
- **The corpus**, checked with a scratch script (task 5 makes it
  `tools/flexcheck.py`): of the 33 sources on `source.dsk` (less
  `intpag.asm`, which isn't one), ASMB assembles 30, and the other
  three report errors in ASMB too (`checkrnd.asm`'s `CLRD`, and
  `form68.txt`'s and `test68.txt`'s blanks in parentheses). Of the 30,
  `cputest.txt` and the 26 others without macros translate, assemble
  and link to ASMB's binaries exactly, memory and transfer address;
  `euler.txt`, `pi.txt` and `sqroot.txt` wait for macros (task 4).
- Size: about 230 lines of non-test source (estimate 500): the
  sizes came out simpler with ca69's `.setdp` than with tr69's own
  addresses.

### The asmb dialect's macros as built (milestone 12, task 4)

Checked against ASMB in flexemu (`tools/asmbref.py list`) where the
manual is silent or wrong:

- **Where they are expanded.** In the line reader (`process` in
  `asmb.c`), beneath both passes, so each pass sees the expansion's
  lines as it sees a file's: a call goes through the conditionals,
  `SET`, `IF`s and the rest as any line does. Macros are defined anew
  in each pass. A `MACRO` in a branch ASMB skips defines nothing (its
  lines are skipped, checked).
- **Definitions.** `NAME MACRO` ... `ENDM`, counting the `MACRO`s and
  `ENDM`s of definitions inside it. Comment and blank lines are dropped
  (checked: an IF-skip doesn't count them). A macro's name is found by
  its first 6 characters in any case (`LONGMAC2` calls `LONGMAC1`, with
  a warning; `nop` calls `NOP`, checked), before ASMB's mnemonics and
  directives (a macro may replace one). A second definition is an
  error. A definition is written as comments.
- **Calls.** The call is a comment, then its label alone (ASMB defines
  it at the address, as well as making it `&0`, checked), then the
  expansion's lines. Parameters are separated by commas, each up to a
  comma or a blank, or between `"`s, which are dropped and may enclose
  commas and blanks; a `'` is no delimiter (`'X'` stays `'X'`, and
  `'A,B'` is two parameters, checked). `&0`-`&9` are put in anywhere in
  a line, `\&` is `&`. **A parameter the call leaves out is nothing**,
  as the manual says, with a warning: ASMB itself puts in text left by
  earlier calls (after `MA A,B,C`, `MB X` has `&2` = `B` but `&3`
  empty, and later calls read bytes like $D3; checked), which no
  translation can reproduce. The corpus gives every parameter it uses.
  `RPT` before a call repeats the call (checked).
- **IF-skips** (`IF expr,n`, and `IFN`, `IFC`, `IFNC`): skip when the
  condition holds; `+n` goes to the line `n+1` after, `-n` to the line
  `n` before (`-1` is the line before the IF), counting the lines kept;
  past the last line the expansion ends, before the first it goes to
  the first (all checked). tr69 needs to know the condition. In a branch
  ASMB skips, an IF-skip nests as an IF, needing an `ENDIF` (checked).
  The IF-skip is a comment. An expansion that reads more than a million
  lines is an error (a loop that never ends).
- **`EXITM`** ends the expansion, closing the IFs it opened (`IFNC
  &2,YES` / `EXITM` / `ENDIF`, whose `ENDIF` is never read). **`DUP n`
  ... `ENDD`** repeats its lines 1 to 255 times; not nested. Outside a
  macro, `EXITM`, `DUP`, `ENDD` and `ENDM` are errors, and `LIB` in a
  macro is one, as the manual says.
- **Messages and the line map.** tr69's messages from an expansion's
  lines are at the definition's lines, with a note at each call ("in a
  call of macro 'NAME'"), as ca69's are; the line map gives all of an
  expansion's lines the outermost call's line (`Tr.map_at`), so ca69
  --dialect's messages and `--dump-lines` show the call.
- **Where ASMB fails.** A call inside a definition (`TWICE MACRO` /
  `PUT &1,&2`) is an error in ASMB's second pass ("UNRECOGNIZABLE
  MNEMONIC OR MACRO", the address moving on 5 bytes), and so is a
  parameter as the mnemonic or in the label field of a definition's
  line (`&3` as the manual's example has it, `&0X`), though ASMB's
  expansions use them (checked). tr69 expands them without complaint;
  `tests/asmb/` leaves them out, and `tr69_asmb_macro_lines` checks a
  call inside a macro.
- **Tests**: `tests/asmb/macro` (parameters, `&0`, `\&`, `"`s, names in
  any case, a macro replacing a mnemonic, a definition inside one, `RPT`
  before a call, `IFC` on a parameter) and `mskip` (IF-skips forwards,
  backwards, past both ends, in a skipped branch; `EXITM`; `DUP`)
  against ASMB's binaries; `tr69_asmb_macro_lines` and the messages
  (`asmb-macro-errors.asm`).
- **The corpus**: `euler.txt`, `pi.txt` and `sqroot.txt` now translate,
  assemble and link to their `.CMD`s exactly, as the other 27 of the 30
  sources ASMB assembles do (with `keytest.asm` compared with ASMB's own
  build, as before: its `.CMD` on the disk differs).
- Size: about 470 lines of non-test source (estimate 500).

### The acceptance and ca69 --dialect asmb as built (milestone 12, task 5)

- **`ca69 --dialect asmb`**: its `-D` gives `&A`-`&C` (`-D A=TEXT`),
  as `tr69 -D` does, so ca69 now reads `-D`'s arguments once the
  dialect is known; `tr69_parse_parameter` (in `tr69.c`, from tr69's
  `main.c`) parses them for both. Without `--dialect`, or with `as9`,
  `-D` defines constants as before; with `a09`, a09's values. `--help`,
  the messages, the man page and the manual name three dialects, and
  say that `--ld-config` writes a FLEX binary's configuration for
  `asmb`.
- **Tests**: `asmb_dialect_NAME` for each `tests/asmb/` source, as
  `a09_dialect_NAME` (assembled directly, for `-D`, then linked and
  compared), and `ca69_asmb_parameter`.
- **The manual**: the `tr69` chapter's "The asmb dialect" (an example,
  `banner.asm`, with a macro and `END`'s transfer address, checked by
  hand against ASMB and run in flexemu; parameters; what the
  translation does; what it leaves out), and its "How it is checked";
  the asmb dialect in "Legacy dialects", ca69's options, the
  introduction and `ca69.1`. `manual_tr69_banner.s` and `.cfg` check
  the example's output.
- **`tools/flexcheck.py`**, the acceptance: extracts `source.dsk` with
  `dsktool -t`, and for each `.TXT` and `.ASM` on it (less
  `intpag.asm`, binary bytes) builds ASMB's binary (in flexemu, through
  `asmbref.assemble`, whose flexemu run is now `asmbref.run_flex`), then
  ld69's through `tr69` and through `ca69 --dialect asmb`, linked with
  `-e __TRANSFER` when the configuration's comment says so, and compares
  each with ASMB's (`image_compare`). Where ASMB's differs from the
  disk's binary (`.CMD`, `.SYS` or `.BIN` of the same name) it says so,
  without failing. `src/tools/cputest.txt` is the disk's `CPUTEST.TXT`
  (checked each run; if it ever differs, both are checked). Then ld69's
  `CPUTEST.CMD`, on a disk of its own, runs in flexemu (`1.CPUTEST`),
  which must print "All Tests succeded". A full run takes under a
  minute.
- **The result** (2026-12-03): of the 34 sources, ASMB assembles 31
  (`tounix.asm` and `tounix.txt` are the same source, counted twice),
  and all 31 give ASMB's binary, memory and transfer address, both
  ways; ld69's `CPUTEST.CMD` prints "All Tests succeded". The three
  ASMB doesn't assemble are `checkrnd.asm` (`CLRD`), `form68.txt` and
  `test68.txt` (blanks in parentheses). ASMB's binaries differ from
  the disk's for `keytest.asm` (as task 3 found) and `gotoxy.txt`
  (`GOTOXY.SYS`): made by another assembler, or from another version
  of the source. `terminal.txt` and `test.txt` have no binary on the
  disk. **Milestone 12 is done.**
- Size: about 60 lines of non-test source (estimate 100), 125 of
  Markdown (150), and 250 of Python, with 50 changed in `asmbref.py`
  (250).

### The VS Code extension and cl69 (milestone 13)

Planned 2026-12-03, at the user's request, before milestone 12's
remaining tasks: an extension for Visual Studio Code that supports
ca69 sources and ld69's configuration files, "similar in capability"
to Cole Campbell's *ca65 Macro Assembler Language Support
(6502/65816)* (`tlgkccampbell/code-ca65`, MIT, 1.2.9, read
2026-12-03).

**What the ca65 extension does.** Everything is in its
`package.json`, a 180-line TextMate grammar and one 140-line
TypeScript file:

- One language, `ca65`, for `.s`, `.asm`, `.a65` and `.inc`, with a
  language configuration that sets `;` as the line comment and pairs
  `()`, `""` and `''`. It turns off hex color decorators (`$FF0000`
  would otherwise show a color swatch).
- A grammar that colors comments (`;` and `/* */`), numbers,
  strings and characters, operators, unnamed labels, labels, and
  each CPU's mnemonics under its own scope. It splits the `.`
  keywords into pseudo-variables, pseudo-functions, control commands
  and block starts and ends.
- Two problem matchers, `$ca65` and `$ld65`, which turn the tools'
  messages into the editor's Problems list.
- Build tasks it detects: `cl65 file`, plus `cl65 -C cfg file` for
  each `*.cfg` in the workspace, for the file being edited, with the
  input, the flags and the path of `cl65` taken from an optional
  `cl65config.json`.

It doesn't handle ld65's configuration files: its grammar is for
sources only. It has no hovers, completion, outline or
go-to-definition.

**Decided by the user** (2026-12-03, before this plan was written):

1. **In this repository**, in `editors/vscode/`. The grammar's
   keyword and mnemonic lists are checked against ca69's scanner and
   opcode table, and the hover text is taken from the manual and the
   opcode table, so the extension stays in step with ca69.
2. **Scope: parity, plus editor help, without a language server.**
   Everything the ca65 extension does, for ca69 sources *and*
   ld69's configuration files. Also: hover text, completion, an
   outline, folding and go-to-definition, all done by the extension
   itself from the text, with no language server. A language server
   (ca69's errors as you type, symbols across the whole workspace)
   is a possible later milestone, and might need ca69 to give
   machine-readable output.
3. **Files.** ca69 sources are `.s` and `.inc` (and `.s69`, for
   anyone who wants a name no other assembler uses). `.asm` is left
   alone, since in this project it means the legacy dialects. An
   ld69 configuration is a `.ld69` file, or a `.cfg` file whose
   content shows it is one. How that is done differs from what was
   put to the user, as follows. VS Code's own `properties` language
   (its built-in `ini` extension, checked in VS Code 1.132) claims
   `.cfg`, and VS Code reads a language's `firstLine` pattern only
   when no extension matched. So the extension can't claim `.cfg` by
   its first line. Instead, when a `.cfg` opens as `properties` or
   `plaintext`, the extension reads it: if, after comments, its first
   word is `MEMORY`, `SEGMENTS`, `FILES`, `SYMBOLS` or `FEATURES`,
   followed by `{`, it switches the document to `ld69-config`
   (`vscode.languages.setTextDocumentLanguage`). A setting
   (`ca69.detectLinkerConfigs`, on by default) turns this off, and
   `files.associations` always wins.
4. **Building: cl69 first.** ca69 has no driver like cc65's `cl65`.
   `cl65` compiles, assembles and links in one command, and every
   build task the ca65 extension makes is just `cl65 [-C cfg] file`.
   At the user's suggestion, the extension is built first without
   build tasks. Then comes `cl69`, a driver for ca69 and ld69. Then
   the extension's build tasks, which run `cl69`.

**The extension** (`editors/vscode/`), in TypeScript, compiled with
`tsc` into `out/`, with no bundler. Its only runtime dependency is VS Code's API. It is a developer tool for this
repository in the way the manual is: the C build, ctest and CI's C
jobs never need Node. Its contents:

- **Languages**: `ca69` (aliases "ca69", "6809/6309 Assembly") and
  `ld69-config` (alias "ld69 configuration"), each with a language
  configuration. For `ca69`: `;` comments, the pairs `()`, `[]`, `""`
  and `''`, and folding markers (below). For `ld69-config`: `#`
  comments, `{}` and `""`. Both turn off color decorators, as the
  ca65 extension does.
- **The ca69 grammar** (`syntaxes/ca69.tmLanguage.json`, written by
  hand). It colors:
  - comments;
  - labels: a name, `@cheap`, `::name` or `:` followed by a colon;
  - the 6809's mnemonics and the 6309's (`keyword.other.opcode.6809`,
    `.6309`), as words in the mnemonic position only, so a label
    named `ldx` doesn't color as one;
  - the `.` keywords, by kind: directives, block directives (`.proc`
    ... `.endproc` and the other pairs), functions (`.lobyte`,
    `.sizeof`), word operators (`.and`, `.mod`), pseudo-variables
    (`.cpu`, `.paramcount`);
  - registers in operands (`a b d e f w q v x y u s pc pcr cc dp`),
    with indexed forms (`,x+`, `,--s`, `[...]`);
  - the operand-size marks `<`, `>`, `<<`, `>>` and `#`;
  - numbers (`$hex`, `%binary`, decimal, and `hex` followed by `h`);
  - strings with escapes, and characters;
  - operators, unnamed-label references (`:+`, `:--`), and
    scope-qualified names (`outer::inner`);
  - a word in the mnemonic position that isn't a mnemonic or a
    directive, colored as a macro invocation.
- **The ld69 grammar** (`syntaxes/ld69-config.tmLanguage.json`): `#`
  comments, the section names, the name being described (`ROM:`,
  `%O:`, `"file":`), the attributes (`start`, `load`, `fillval`,
  ...), their keyword values (`ro`, `rw`, `bss`, `yes`, `srec`,
  `flex`, ...), `%O` and `%S`, numbers and strings. That's the same
  set as the manual's `ld69-config` highlighter
  (`docs/manual/theme/highlight-ca69.js`), plus `flex`, which that
  highlighter lacks.
- **Problem matchers**: `$ca69`, `$ld69` and `$tr69`. All of the
  tools print `file:line[:col]: severity: message` (`diag_format`),
  so the three share one pattern but have separate owners, the way
  the ca65 extension separates `$ca65` and `$ld65`. `fatal error`
  maps to an error. A `note` (from an expanded macro, say) becomes
  information, through a second pattern, since VS Code doesn't
  recognize `note` as a severity. A message with no position
  (`ld69: error: cannot open ...`) has no file to point to; it stays
  in the terminal.
- **Folding**: the language configuration's markers fold a block
  directive to its end (`.proc`/`.endproc`, `.scope`, `.macro`,
  `.repeat`, `.struct`, `.union`, `.enum`, and `.if...`/`.endif`).
  Braces fold in configuration files.
- **Editor help** (tasks 2 and 3, for sources and then for
  configurations; split in two as built): all done from the text of the open file
  and the files it includes. Nothing is assembled.
  - *Hover* over a directive shows its form and description, taken
    from the manual's directive reference
    (`docs/manual/src/ca69-directives.md`, an entry per keyword,
    which `manual_ca69_keywords` keeps complete). Hover over a
    mnemonic shows the CPU it needs and its addressing modes, each
    with its opcode, from `src/common/opcodes.c`, plus a one-line
    description of the instruction ("Add memory to accumulator A
    with carry"). The descriptions are written for the extension
    (`data/mnemonics.json`), since the opcode table has none. A
    script run by the extension's build (`npm run build`) turns the
    manual and the opcode table into `out/data.json`. Hover over a
    symbol shows the line that defines it.
  - *Completion*: directives (with the form as the detail),
    mnemonics, and the file's own symbols. In configuration files,
    completion offers the section names, attributes and values.
  - *Outline* (document symbols): labels and constants (`=`, `.set`),
    nested under the `.proc`, `.scope`, `.struct`, `.union`, `.enum`
    and `.macro` that contain them, and the `.segment` changes. Not
    cheap locals or unnamed labels. In configuration files: the
    sections, with their memory areas, segments, symbols and files.
  - *Go to definition* of a symbol, scope-qualified or not: in the
    file and the files it `.include`s (found as ca69 finds them,
    beside the source and then in the directories of the setting
    `ca69.includeDirs`). For a name the file `.import`s, it looks
    for the `.export` among the workspace's ca69 sources. In a
    configuration file, it goes from a segment's `load` or `run` to
    its memory area.
- **Build tasks** (task 5; as built, under "The build tasks as built
  (milestone 13, task 5)"): a `cl69` task type and the tasks it
  detects, as the ca65 extension's run `cl65`. The tasks are
  `cl69 file` for the file being edited, and `cl69 -C cfg file` for
  each ld69 configuration in the workspace. The settings
  `ca69.toolsPath` (the directory holding the tools; the default is
  `PATH`) and `ca69.buildArgs` replace `cl65config.json`. A task's
  problem matchers are `$ca69` and `$ld69`.
- **Tests**, none of which need VS Code itself:
  - The grammars, with `vscode-tmgrammar-test` (MIT, npm): sources
    annotated with the scope each token must get.
  - The editor help's logic (scanning a source for symbols, scopes
    and includes; finding definitions; reading the data), with
    Node's built-in test runner. The code that talks to VS Code is
    kept thin and checked by hand in an extension host (F5 in VS
    Code).
  - In ctest, so that it runs in the regular CI jobs without Node:
    `vscode_grammar_keywords` (`tests/vscode_keywords.cmake`). It
    checks that the grammar names every keyword in
    `src/ca69/scanner.c` and every mnemonic in `opcodes.c`, and
    nothing else, as `manual_ca69_keywords` checks the manual, and
    (task 2) that `data/mnemonics.json` describes every mnemonic.
- **CI**: a workflow of its own, `vscode.yml`, on one ARM64 Linux
  runner (`npm ci`, build, tests, `vsce package`). It runs only when
  `editors/vscode/**` or one of its inputs changes (`scanner.c`,
  `opcodes.c`, the directive reference). Because it doesn't run on
  every PR, the future ruleset for `main` can't require it. CI's
  other jobs and their cost are unchanged. `tools/linux-ci/check.sh`
  gets the same steps, with Node in its image.
- **Installing**: `npm run package` in `editors/vscode/` makes
  `ca69-VERSION.vsix`, and `code --install-extension` installs it.
  The manual gets a chapter, "Editing in VS Code", under a new part
  for editors (or under "The other tools"), on installing it and
  what it does. It is written in task 1 and extended in tasks 2, 3
  and 5.

**cl69** (task 4; as built, under "cl69 as built (milestone 13,
task 4)"), a driver for ca69 and ld69, which follows `cl65`
as ca69 follows ca65. That is: `cl69 [options] file...` assembles
each source (`.s`, `.s69`, `.asm`), then links all the objects with
the `.o`, `.obj`, `.lib` and `.a` files given, in the order given. It
deletes the objects it made, unless `-c` (assemble only) is given.
The output is named `-o`, or else after the first file. It takes
`cl65`'s options that mean something here (not `-t`: there are no
targets): `-c`, `-o`, `-C`/`--config`, `-g`, `-l`, `-m`, `-vm`,
`-Ln`, `-u`, `-L`, `--cpu`, `--feature`, `-I`/`--asm-include-dir`,
`--bin-include-dir`, `--asm-define`, `-Wa` and `-Wl` (pass options
through), `--obj-path`, `--lib-path`, `--cfg-path`. cl65's `-D` is
for the C compiler, so `--asm-define` defines a symbol for the
assembler; and ca69's own options (`--dialect`, ...) pass through
`-Wa`. Which of cl65's options to take, and its behavior when one
of the tools fails, are checked against cc65 2.19's `cl65` in the
task. Proposed (question 1): ca69 and ld69 run **inside** cl69. Their
`main.c` become thin wrappers around a function each in their
libraries (`ca69_main`, `ld69_main`, with the diagnostics' program
name set per step). cl69 then links `ca69asm` and `ld69lib` and
calls them. That's portable C11, unlike `cl65`, which spawns the
tools with POSIX or Windows calls, and there are no tools to find
on `PATH`. cl69 gets a chapter in the manual, a man page, `--help`
checked against both (`manual_cl69_options`), and installs with the
other tools.

**Tasks** (estimates in lines of non-test code):

| Task | Work | Estimate |
|---|---|---|
| 1 | The extension: `editors/vscode/`, both languages and grammars, the `.cfg` detection, folding, problem matchers, grammar tests, `vscode_grammar_keywords`, `vscode.yml` and `check.sh`, the `.vsix`; the manual's chapter | 250 of TypeScript and JSON settings, 700 of grammar JSON, 120 of Markdown |
| 2 | Editor help: hover (the data script, `mnemonics.json`), completion, outline, go-to-definition, for sources and configurations | 700 of TypeScript, 230 lines of descriptions |
| 3 | `cl69`, with ca69 and ld69 as library calls; its chapter, man page and tests | 450 of C, 150 of Markdown |
| 4 | Build tasks in the extension, run by cl69; settings; the chapter finished. Milestone 13 done. | 250 of TypeScript, 60 of Markdown |

Task 2 came to about 1,290 lines of code and was split in two, at
the user's choice, as PRs not stacked: the help for sources stayed
task 2, the help for configurations became task 3, and cl69 and the
build tasks became tasks 4 and 5 (see "The editor help as built
(milestone 13, tasks 2 and 3)"). The table above is the plan as it
was made.

**Questions for the user** (each settled by the user, as proposed,
after the plan's PR, #86, merged, 2026-12-03):

1. **cl69 runs ca69 and ld69 in its own process, or as programs?** (Decided: as proposed.)
   Proposed: in-process, as above. One executable, and portable C11.
   The alternative spawns `ca69` and `ld69` as `cl65` spawns its
   tools. That changes neither tool, but it needs `system()` (with
   quoting that differs between shells) or a POSIX and a Windows
   path, and it needs to find the tools.
2. **The extension's version.** (Decided: as proposed.) Proposed: the same as ca69's
   (`PROJECT_VERSION`), checked by a ctest, since the extension
   describes the tools of that version. The alternative is a version
   of its own, starting at 0.1.0.
3. **Publishing.** (Decided: as proposed.) Proposed: a `.vsix` built locally while the
   repository is private. When it is made public, publish it on the
   Visual Studio Marketplace and on Open VSX (for VSCodium and
   Cursor) under a publisher `ceharris`, with a workflow that
   publishes on a tag. That joins the "when the repository is made
   public" list in `CLAUDE.md`.
4. **Legacy dialects in the editor.** (Decided: as proposed.) Proposed: not in this
   milestone. as9, a09 and asmb sources (`.asm`) could each get a
   grammar later: comments in column 1 starting with `*`, labels
   without colons, their own directives. The alternative adds one
   grammar for all three now, as a task 5.
5. **Where the chapter goes.** (Decided: as proposed.) Proposed: a new part, "Editors",
   after "The other tools", since the extension is not a tool the
   suite installs. The alternative is a chapter under "The other
   tools".

### The extension as built (milestone 13, task 1)

As planned, with these differences and findings:

- **The ca69 grammar is made, not written whole.** It needs the same
  lists of words (the mnemonics above all) in several rules' regular
  expressions, and TextMate has no way to name them once. So
  `syntaxes/ca69.template.json` is written by hand with `{{name}}`s
  in it, the lists are in `syntaxes/words.json`, and
  `scripts/build-grammar.mjs` (in `npm run build`) puts them together
  into `ca69.tmLanguage.json`, which is not committed. ctest's
  `vscode_grammar_words` reads `words.json` with CMake's
  `string(JSON)`, so it checks the lists without Node.
- **Statements are recognized whole.** Each kind of statement
  (instruction, directive, block definition, constant, member, macro
  call, label) is one rule whose `begin` takes the optional label and
  the first word together, so a mnemonic colors only where a
  statement starts (`::ldx:` is a label), and registers and size
  marks color only in instructions' operands.
- **Members of a structure** (`count .byte`, `pos .tag Point`) needed
  a rule of their own, found by running the grammar over the
  project's 104 ca69 sources (`tests/`, the manual's examples):
  they colored as calls of a macro `count`. Also found that way:
  `.ident("name") = 1` starts a statement with a function, so only
  the operators written as words and `.paramcount`, `.time` and
  `.version` are errors there. Nothing else in those sources colors
  as an error.
- **The `.cfg` test** is a regular expression over the first 4 KB;
  its first form backtracked exponentially on a run of `#`s, which
  the unit tests caught (a comment must now end at a line feed).
- **ld69's configuration**: `CONDES` (a feature, so an entry, not an
  attribute), `FORMATS` and `bank` color as errors.
- **`note`** needs no pattern of its own: VS Code maps a severity of
  `note` to information itself (checked in VS Code 1.132's
  problem-matcher code), and `fatal error`, which it doesn't
  know, falls back to the matcher's default, error.
- **The `.vsix`** holds `LICENSE`, copied from the repository's root
  by `scripts/prepublish.mjs` (vsce wants one beside `package.json`).
- **CI**: `vscode.yml` runs on one ARM64 runner with Node.js 22
  (`npm ci`, `npm test`, `npm run package`); `check.sh`'s image takes
  Node.js from the `node:22-bookworm-slim` image, since Ubuntu
  24.04's is 18, too old for `node --test`'s globs and for vsce.
- No test runs VS Code itself. The `.vsix` was checked to install
  (VS Code 1.132, a profile of its own); the editor's behavior, and
  the `.cfg` detection's code, are for the user to check by hand in
  review.
- Size: about 600 lines of non-test code (the grammar template 317,
  the configuration grammar 102, the word lists 76, TypeScript and
  scripts 107; estimate 250 and 700), 120 lines of the CMake check,
  and 135 of Markdown (estimate 120).

### The build tasks as built (milestone 13, task 5)

As planned, with these differences:

- **The task for the file being edited is `cl69 -c file`**, "assemble
  *file*", not `cl69 file`: as built (task 4), cl69 needs `-C` to
  link, having no target's configuration to fall back on as cl65
  has. The others are `cl69 -C cfg file`, "build *file* with *cfg*",
  for each `.ld69` file of the workspace folder, and each `.cfg` file
  that is a configuration (read as the detection reads it, and only
  while `ca69.detectLinkerConfigs` is on).
- **A problem matcher of its own, `$cl69`.** The plan gave the tasks
  `$ca69` and `$ld69`; but the matchers have the same pattern, and
  VS Code runs each of a task's matchers on every line, so each
  message would be listed twice. That holds for task 1's example
  task (`make`, with both), which the chapter and the README now
  give `$cl69` alone, saying why.
- **The task type** `cl69` has `file` (needed), `config` (without
  one, the source is only assembled) and `args` (more of cl69's
  options, before `ca69.buildArgs`), so `tasks.json` can build a
  program of several sources (the others in `args`, since cl69 takes
  options and files in any order). `ca69.toolsPath` may be relative
  to the workspace folder; cl69 runs there, with the paths relative
  to it, so the matchers' `autoDetect` finds the files.
- `src/tasks.ts` makes each task's command, arguments and name, and
  the detected tasks, without VS Code's API (unit tests); the
  provider in `extension.ts` (activated by `onTaskType:cl69`) finds
  the configurations and makes the `vscode.Task`s. No test runs VS
  Code itself.
- Size: about 50 lines of TypeScript in `tasks.ts`, 65 in the
  provider, 60 of `package.json` (estimate 250), and 70 of Markdown
  (estimate 60).

### cl69 as built (milestone 13, task 4)

**cl65 2.19, checked** (probes and `src/cl65/main.c`), and **decided by
the user** (2026-12-03) where it does something the plan didn't cover:

- cl65 assembles each source when it reaches it on the command line,
  so an assembler option applies only to the sources after it
  (`cl65 -c a.s -l x.lst` writes no listing). **Decided**: in cl69,
  options apply to every file, wherever they are written.
- With several sources, cl65 gives `-c -o FILE` and `-l FILE` to each
  assembly, so each writes the same file and the last wins.
  **Decided**: both are errors in cl69 with more than one source ("-o
  names one object, but there are 2 sources").
- cl65 deletes the objects it made only after a link that worked;
  after a failure they stay beside their sources. **Decided**: cl69
  deletes the objects it made to link whether or not the build worked
  (with `-c`, those made before a failure stay).
- **Followed, as the user agreed**: each object beside its source
  (`sub/a.s` makes `sub/a.o`); the output named after the first file,
  its directory kept and its extension dropped (none if it has no
  extension, leaving ld69's `a.out`); stopping at the first step that
  fails, with status 1; "don't know what to do with" a file of another
  kind (extensions in lower or upper case, as cl65's table has them);
  no files a warning, with status 0; `-Wa` and `-Wl` taking their list
  as the next argument and splitting it at commas.
- cl65's `--obj` files come before all the others on ld65's command
  line; cl69 links them where they are given, with the rest.
  `--cfg-path` is cl69's own search (ld69 has no such option): the
  configuration as `-C` names it, else in each directory in turn.
  `-v`, `-t`, `-D` (cl65's, for its C compiler) and the C compiler's
  other options aren't taken; ld69's `--dbgfile`, `-e` and the like go
  through `-Wl`.

**How it runs the tools.** ca69's and ld69's `main.c` became
`driver.c`, with `ca69_main()` and `ld69_main()`, in the libraries
`ca69driver` and `ld69driver`; the commands' `main()` calls them.
cl69 makes each step's command line and calls them in its process.
Their only global state is the diagnostics' counters, which each
`*_main()` resets, and the source-file table, which keeps growing
harmlessly. No code calls `diag_fatal()`; the one early exit,
`xmalloc` running out of memory, is covered by an `atexit()` handler
that deletes the objects.

**Tests**: `cl69_driver` (`tests/cl69_check.cmake`, on
`tests/data/cl69/`) runs each case in a fresh copy of the data, and
checks the files cl69 made and left, the images, and the messages:
the naming, `-c`, options after the files, `-Wa`/`-Wl`, `--cfg-path`,
`--obj`, objects and libraries linked in order, a failed assembly and
a failed link (no objects left), and the command line's errors.
`manual_cl69_options` and `manual_cl69_man_options` check the help
against the chapter ("cl69, the driver", first under "The other
tools") and the man page; `install` checks the installed `cl69`.

Size: about 370 lines of C in `cl69`, 60 of them its help (estimate 450), the drivers'
moves, 120 lines of the CMake test, and 230 of Markdown (the chapter
and the man page; estimate 150).

### The editor help as built (milestone 13, tasks 2 and 3)

As planned, with these differences and findings:

- **Split in two.** As written, the help came to about 1,290 lines
  of TypeScript and script (estimate 700), and 225 lines of
  descriptions (estimate 230). At the user's choice it went up as
  two PRs, not stacked: task 2, the help for sources (about 960
  lines: the scanner 510, the VS Code providers 210, the data
  script 120, the help text 70, the lookup across files 50), then
  task 3, the help for configurations (about 330 more: reading a
  configuration and what goes where the cursor is, its providers,
  and the attributes' descriptions from the manual's chapter on
  configurations, `ld69-config.md`). The whole was kept on the branch
  `m13-config-help-full-wip` (pushed, with no PR), and task 3 was
  taken from it once task 2 had merged (#91); the branch was then
  deleted.
- **The modules**: `src/source.ts` reads a source a line at a time
  into scopes and symbols (labels, constants, `.set` variables,
  members of structures, unions and enums, cheap locals, macros and
  their parameters, `.local` names, `.define`s, imports, exports),
  includes and segment changes, and finds what a name refers to, as
  ca69 does: from the scope outwards, `::` as written, a cheap local
  in its set (from one ordinary label or constant, `.proc` or
  scope's end to the next). `src/workspace.ts` finds included files
  as `input_find` does (beside the including file, then beside each
  file around it, then the include directories) through a `Loader`,
  which gives the extension's open editors' text, or the unit tests'
  files. `src/help.ts` makes the hovers' Markdown. None of them uses
  VS Code's API; `src/extension.ts` is the providers around them.
- **The data**: `scripts/build-data.mjs` (in `npm run build`) makes
  `out/data.json` from the directive reference (an entry per `###`
  heading; its first paragraph is the form when it is only code,
  `.if expr` ... [`.else` ...] `.endif` included; links become their
  text, in italics; the operators' and the words not supported come
  from their tables) and from the opcode table (each entry's macro
  gives its addressing modes, its arguments the opcodes; `tfm`'s four
  forms follow its base opcode). It fails if a mnemonic has no
  description. ctest's `vscode_grammar_words` checks that
  `data/mnemonics.json` describes the opcode table's mnemonics and
  nothing else, without Node.
- **`.repeat`'s counter** (`.repeat 4, i`) is a name, which the plan
  didn't list: it is known to the lines repeated, in a scope of its
  own around which those lines' labels stay in the scope around.
  Found by resolving every name of an operand in the project's 140
  ca69 sources (`tests/`, the manual's examples): 125 of 1,072 didn't
  resolve at first. After the counter and a fix to scopes opened
  inside a `.repeat`, 112 are left: artifacts of that check (it didn't
  skip C comments or `.macro` lines), one name that needs `-i`, and
  one that no line defines. All 83 uses of imported names in the Mk2
  ROM's modules (`tests/link/mk2/`) find their exports.
- **A `.local` name** is found at its label, not its `.local`, when
  both are in a macro; an import is found at its definition when the
  same source defines it (`.global`).
- **C comments** (`/* */`, which `.feature c_comments` allows) are
  skipped whether or not the feature is on, and so is anything else
  a feature changes; `.case` and `-i` are not followed.
- **Configurations** (task 3): `src/config.ts` reads a configuration
  into its sections, entries and attributes, as far as it goes (one
  being edited may be incomplete), and tells what goes where the
  cursor is: a section, an entry, an attribute, or an attribute's
  value, following ld69's syntax (commas between attributes may be
  left out, so a word followed by `=` after a value starts the next
  attribute). Each section's attributes and the words they take are
  listed in `build-data.mjs`, which takes their descriptions from the
  tables of `ld69-config.md` (`FEATURES`' `default` and `FILES`'
  `format` have none there, so the script gives them). Every `load`
  and `run` of the project's 41 configurations goes to its memory
  area, but for `tests/data/bad.cfg`'s, which names none on purpose.
- **The `.vsix`** gets `out/data.json`; `data/` and the scripts stay
  out of it.
- **CI**: `vscode.yml` also runs when the opcode table, the
  directive reference or the chapter on configurations changes, since
  `out/data.json` is made from them.
- No test runs VS Code itself: the providers' code is for the user
  to check by hand in review, as task 1's was.

## Architecture

### Common library (`src/common`)

- String pool, dynamic arrays, memory helpers.
- Diagnostics (errors/warnings with source positions).
- Expression tree representation and serialization.
- Object file reader/writer.
- 6809/6309 opcode tables, tagged by CPU.

### Assembler (`src/ca69`)

1. **Scanner** — ca65-style tokens with source positions. The scanner is
   context-free: unnamed-label references (`:+`), size prefixes (`b8:`) and
   the size-forcing use of `<`/`>`/`<<` are recognized by the parser, which
   uses each token's "whitespace before" flag to tell `bne :-` from
   `lda b8:-1,x`. Tokens are self-contained (identifier and string text is
   interned), so macro bodies can be stored and replayed as tokens.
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
7. **Segments and fragments** — literal bytes, fixups, fills, and sizable
   instruction fragments; a layout pass relaxes the sizable fragments (see
   "Instruction sizing and forward references").
8. **Output** — object file writer, listing writer.

### Linker (`src/ld69`)

1. Config file parser.
2. Object and library loader (libraries from milestone 8: members
   linked only when needed).
3. Segment collection and placement.
4. Symbol resolution.
5. Fixup and assertion evaluation.
6. Output writers (binary, S-record, Intel HEX), map file, label file.

### Archiver (`src/ar69`, milestone 8)

`ar69`'s operations, on the library model in `src/common/libfile`
(the format of `docs/LIBRARY.md`, as `objfile` is `docs/OBJECT.md`'s),
which `ld69` and `od69` read too.

### Translator (`src/tr69`, milestone 7)

A library (`tr69lib`), used by `tr69`'s `main.c` and by `ca69
--dialect`: reads a legacy source line by line, splitting fields with
the dialect's rules and the opcode table from `src/common`; parses
operands by the dialect's expression rules; tracks the symbols defined
so far (for forward references) and the `ORG` blocks (for segments and
the linker configuration); and gives the translated text with the
source line of each output line.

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
  map files, and expected diagnostics. A CMake script run by ctest
  (`tests/run_and_compare.cmake`) runs a command and compares its output
  file or stdout with an expected file (`cmake -E compare_files`), so
  tests are portable to Windows without a shell. Expected images are
  small, checked-in binaries next to their sources under `tests/link/`.
- Milestone 3's "real programs build" is shown by the SB 6809 Mk2 ROM
  (`../mk2/rom`: `monitor`, `acia`, `stdio`, `registers`, `vectors` and
  their include files), ported from lwasm syntax to ca65 syntax and
  copied into `tests/link/` with the user's agreement (review of #19).
  ca69's image is compared with lwlink's build of the original; where
  lwasm gives forward references their largest size and ca69 relaxes
  them, the lwasm sources force the sizes. MS BASIC, which the ROM
  includes as a binary, isn't copied: the test's `.incbin` reads a small
  stand-in file, and the lwlink build uses the same file.
- The ROM test (milestone 3, task 12) is in `tests/link/mk2/`, whose
  README gives the port's conversion rules and how the expected image was
  built. The 32K image is identical to lwlink's. No forward reference was
  sized differently; the one difference was `ldb INPUT_BUF_SIZE` (a
  constant address, $50), which lwasm's object mode assembles as
  extended because it assumes no direct page there, and ca69 as direct
  because it assumes page 0. The reference build forces it direct. The
  port needed nothing ca69 or ld69 lacked: lwasm's `extern` in shared
  include files became `.global`, as ca65 requires.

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
to load and run (in usim, as an SB 6809 Mk2: see "Milestone 4 outputs").

## Milestones

| # | Milestone | Done when |
|---|-----------|-----------|
| 0 | Skeleton: CMake project, common library, diagnostics, test harness, golden-file generator | `ctest` runs a trivial test (**done**) |
| 1 | Scanner, expressions, full 6809/6309 instruction encoder (split into tasks; see "Current status") | Golden tests pass for every opcode and addressing mode; all ca69/lwasm disagreements resolved against the datasheets; high-risk areas reviewed by hand (**done**) |
| 2 | Relocatable segments, `.segment`, `.import`/`.export`; object format, `od69`, minimal `ld69` (config parsing, raw binary output) | Two modules assemble, link, and produce a correct image (**done**) |
| 3 | Core ca65 features: segment attributes and direct segments, `.importdp`/`.exportdp`/`.globaldp`/`.global`, `.org`, data directives, `.include`/`.incbin`, `.setcpu`, `.if`, simple macros, cheap locals, unnamed labels, `<`/`>` mode directive, `.setdp`, `.assert`; `bss` segments in `ld69` | Real programs build (**done**) |
| 4 | Listing, S-record and Intel HEX output, map file, label file | Output loads on hardware or in an emulator (**done**) |
| 5 | Scopes and data structures: `.proc`/`.scope` and qualified names, `.struct`/`.union`/`.enum`/`.tag`/`.sizeof`, `.set`, `.referenced`, segment and CPU shortcuts; tests compared with ca65 | Each feature gives the symbol values and bytes ca65 2.19 gives (**done**) |
| 6 | Text and tokens: `.repeat`, `.define`, token and string functions, `.match`, `.charmap`, ca65's text features, and the small directives (`.fatal`, `.end`, `.time`, ...) | Likewise (**done**) |
| 7 | Translating legacy sources: `tr69` and `ca69 --dialect`, the `as9` dialect first; the linker configuration the translation implies (`--ld-config`) | `ExBasROM.asm` translates to as9's bytes, and `msbasic.s` to `msbasic.bin`, which the Mk2 runs (**done**) |
| 8 | Libraries: `ar69` and its archive format; `ld69` linking only the members a program needs; `.forceimport` | A program links against a library of the Mk2 ROM's modules to the same image as from the objects (**done**) |
| 9 | Linker features and debug information: configuration expressions, `SYMBOLS` and `ld69 -D`, `%S` and `-S`, memory areas' symbols, `run`/`offset`/`align_load`/segment `fillval`, an entry point, `--dbgfile` with line tables, VICE's label-file format | Each as ld65 2.19, where ld65 has it (**done**) |
| 10 | Documentation: a user's manual for every tool, how to build and install, and getting started, in Markdown with mdBook; HTML (on GitHub Pages once the repository is public), one PDF and man pages | The manual builds as HTML and a PDF with bookmarks, covers every option and keyword (tests), and its getting-started project builds (see "Current status") (**done**) |
| 11 | The `a09` dialect for `tr69` and `ca69 --dialect`, for the CoCo's ROM sources; getting started on the CoCo | Each of `coco_roms`' 14 ROM images builds to its original's SHA-1, and Extended Color BASIC runs under XRoar as the chapter says (**done**) |
| 12 | The `asmb` dialect for `tr69` and `ca69 --dialect`, for sources written for TSC's FLEX assembler, with its macros; FLEX binaries from `ld69` | `cputest.txt` and flexemu's `source.dsk` sources build to the FLEX binaries ASMB makes from them (**done**) |
| 13 | A VS Code extension for ca69 sources and ld69's configuration files; `cl69`, a driver for ca69 and ld69, as `cl65` is for cc65's tools | The extension highlights, explains (hover, outline, go-to-definition) and builds sources, and is checked against ca69's keywords and mnemonics; `cl69` builds a program in one command (**done**) |

Decisions for milestone 10 are under "Documentation (milestone 10)";
milestone 11's under "The a09 dialect (milestone 11)"; milestone
12's under "The asmb dialect (milestone 12)"; milestone 13's under
"The VS Code extension and cl69 (milestone 13)".
Decisions for milestones 5, 6, 8 and 9 are under "Milestones 5, 6, 8
and 9"; for milestone 7, under "Translating legacy sources (milestone
7)"; for milestones 8 and 9, also under "Libraries (milestone 8)" and
"Linker features and debug information (milestone 9)".

## Current status

*Updated 2026-12-03 (#103, `tools/provenance.py`, merged). Update this section whenever a PR merges.*

**Milestone 0 — done.** PR #1 (skeleton, shared library, golden tooling),
PRs #2/#3 (GitHub Actions CI); later, #55 (`tools/linux-ci/check.sh`,
CI's Linux jobs run locally in Docker for when GitHub's CI can't run).

**Milestone 1 — done.** Done as these tasks, each its own PR:

| Task | Work | Status |
|---|---|---|
| 1 | Scanner (`scanner`, `--dump-tokens`) | merged (#4) |
| 2 | Token reader, expression parser and evaluator (`tokreader`, `expr`, `exprparse`) | merged (#5) |
| 3 | Opcode tables; a statement parser reading `label: mnemonic operand`; 6809 inherent, immediate, direct and extended modes; first golden-file comparisons with lwasm | merged (#6) |
| 4 | Indexed addressing: all postbyte forms, size-forcing operators and prefixes (`<<` `<` `>`, `dp:` `ext:` `b5:` `b8:` `b16:`), the zero-offset rule. The highest-risk area; review by hand against the datasheets | merged (#7) |
| 5 | Relative branches; register-list and register-pair instructions (`pshs`/`puls`, `tfr`/`exg`) | merged (#8) |
| 6 | 6309 extensions: W/E/F/Q registers, `tfm`, bit operations, `ldq`, extra register codes | merged (#9) |
| 7 | Relaxation of forward references (sizable fragments and the layout pass) | merged (#10) |

**Milestone 2 — done.** Planned in #11 and done as these tasks (decisions
under "Segments and relocatable values", "Object file format", "Linker"
and "Command lines"):

| Task | Work | Status |
|---|---|---|
| 1 | Relocatable values: labels are segment-relative; expressions evaluate to a constant or a relocatable value; same-segment differences, branches and `label,PCR` stay assembly-time constants; everything else becomes a fixup that keeps its expression. Still one segment. | merged (#12) |
| 2 | Directives: a directive dispatcher in the statement parser, then `.segment` (each segment its own fragments and layout), `.import`, `.export`. | merged (#13) |
| 3 | Object format: spec in `docs/OBJECT.md`; an in-memory model, writer and reader in `src/common/objfile`; expression trees and their evaluator move from `src/ca69` to `src/common` (the parser stays). Round-trip unit tests. | merged (#14) |
| 4 | `ca69` writes object files (`-o`); `od69` prints every section in readable form. Command-line tests compare `od69` output with expected text. | merged (#15) |
| 5 | `ld69` config parser: ld65 config syntax, `MEMORY` and `SEGMENTS` with the milestone 2 subset, errors with `file:line:col`. Unit tests. | merged (#16) |
| 6 | Linking without imports: load objects, concatenate same-named segments, place them in memory areas, apply fixups with range checks (errors at the source position recorded in the object), write raw binary files. | merged (#17) |
| 7 | Imports and exports: symbol resolution, unresolved and duplicate-export errors, `define = yes` symbols (`__NAME_LOAD__`, `__NAME_SIZE__`); end-to-end two-module tests comparing images byte for byte. Milestone 2 done. | merged (#18) |

**Milestone 3 — done.** Planned in #19 as these tasks
(decisions under "Milestone 3 directives", "Direct page segments",
"`.setdp`", "Object file format", "Linker" and "Testing"):

| Task | Work | Status |
|---|---|---|
| 1 | Data directives: `.byte`, `.word`, `.addr`, `.dbyt`, `.dword`, `.lobytes`, `.hibytes`, `.asciiz`. | merged (#20) |
| 2 | Reserved space: `.res` and `.align` (a padding fragment that layout recomputes); uninitialized space and segment alignment in object files (`OBJECT.md`, `objfile`, `od69`); `ld69` fills uninitialized bytes with `fillval`, ends images at the last initialized byte, and accepts `type = bss`. | merged (#21) |
| 3 | Cheap locals and unnamed labels: `@name` scopes in the symbol table, `:` and `:+`/`:-` references, errors for references with no target. | merged (#22) |
| 4 | Input files and modes: a stack of input sources under the token reader; `.include`, `.incbin`, `-I`; `.setcpu`; `.feature lt_gt_bytes` and `--feature`. | merged (#23) |
| 5 | Conditionals: `.if`, `.elseif`, `.else`, `.endif`, `.ifdef`, `.ifndef`, `.ifconst`; `.defined()`, `.const()`; `.error`, `.warning`, `.out`; `-D`. | merged (#24) |
| 6 | Macros: `.macro`/`.endmacro`, parameters, `.local`, `.exitmacro`, `.paramcount`, `.ifblank`/`.ifnblank`/`.blank()`; an expansion is another input source, replaying stored tokens. | merged (#25) |
| 7 | `.org` and `.reloc`: absolute regions inside a segment, written to object files; `AsmOptions.absolute` becomes an implicit `.org`. | merged (#26) |
| 8 | Address sizes in `ca69`: `.segment "NAME": direct`, `.importdp`, `.exportdp`, `.globaldp`, `.global`, `name: direct` in their lists, `.export name = expr`; direct addressing for direct symbols; address sizes written to objects. | merged (#27) |
| 9 | Address sizes in `ld69`: the one-page rule for direct segments, consistent address sizes across objects, direct imports of absolute exports. | merged (#28) |
| 10 | Assertions: an assertions section in object files (`OBJECT.md`, `objfile`, `od69`); `.assert`; `ld69` checks assertions after placement. | merged (#29) |
| 11 | `.setdp`: both forms, direct addressing of absolute addresses in the page, page assertions for link-time direct references (kind 2 in the assertions section; `ld69` checks them). | merged (#30) |
| 12 | The end-to-end Mk2 ROM test: the ROM ported to ca65 syntax in `tests/link/`, its image compared with lwlink's build of the original. Milestone 3 done. | merged (#31) |

Task 2 needs 1 (they share the data-directive code). Task 6 needs 4
(an expansion is an input source) and 5 (`.ifblank`, and skipping
`.macro` bodies in false conditionals). Task 9 needs 8; task 11 needs
8, 9 and 10; task 12 needs all the others. Tasks 1, 3, 4, 7, 8 and 10
depend on nothing else in the milestone. Estimates were 250 to 600
lines of non-test source each (milestone 2's ran over theirs); a task
that grows past about 700 lines is split. The original task 11 was
split in two before it started (`.setdp`, then the Mk2 ROM test), by
the user's decision. (The split was estimated from about 6,500 lines of
ROM source; without MS BASIC, which isn't ported, it is about 1,100.)

**Milestone 4 — done.** Planned in #32 as these tasks (decisions under
"Milestone 4 outputs"); all merged (#33, #36, #38, #39, #40):

| Task | Work | Status |
|---|---|---|
| 1 | Listing: the input layer records each line it reads (file, depth, text, in a false conditional or a macro body, from an expansion), and each statement its line; `-l`/`--listing`, `--list-bytes`, `--list-expansions`, `.list`, `.listbytes`; the listing writer (`src/ca69/listing.c`). `--bin-include-dir`. | merged (#33) |
| 2 | Output formats: `FILES` in the configuration (`format = bin`, `srec`, `ihex`); S-record and Intel HEX writers; the Mk2 ROM written in both, compared with expected files. | merged (#36) |
| 3 | Map file: `-m`/`--mapfile` and `-vm`; every export computed on every link; a label/constant flag on exports (`OBJECT.md`, `objfile`, `objout`, `od69`). | merged (#38) |
| 4 | Labels and the label file: `ca69 -g`/`--debug-info` writes a labels section (`OBJECT.md`, `objfile`, `objout`, `od69`); `ld69 -Ln` writes a label file of `NAME=VALUE` lines. | merged (#39) |
| 5 | Loading in an emulator: an SB 6809 Mk2 machine for usim (`tools/mk2emu/`), a small program for the Mk2's RAM, and a script that runs the ROM as `ld69` wrote it, loads the program through the monitor's `H` command (fixed in the ROM; see "Loading in an emulator"), calls it and checks what it prints. Milestone 4 done. | merged (#40) |

Estimates were about 550, 400, 450, 350 and 150 lines of non-test
source; the tasks came to about 540, 240, 260, 185 and (task 5, a
developer tool outside the build) 330 lines of C++ and Python. Along
the way, CI moved to Linux only on ARM64 runners, with macOS and
Windows built only when started by hand, and no run for Markdown-only
changes (#34, #35, #37; see CLAUDE.md).

What milestone 4 leaves for milestone 5:

- `ca69 -l` lists every line read, with each statement's bytes on the
  line it is listed with (`src/ca69/listing.c`); the input stack
  reports each line it starts (`InputStack.on_line`), including the
  lines of macro expansions.
- Objects record whether each export is a label or a constant, and
  with `-g` the other labels (section 7); `ld69` computes every export
  on every link, and writes maps (`-m`, `-vm`) and label files
  (`-Ln`, `NAME=0xVALUE` only) from `src/ld69/map.c`.
- `FILES` gives each output file a format: `bin`, `srec` or `ihex`
  (no entry point yet: `S9` and the Intel HEX end record carry 0).
- The Mk2 ROM in `tests/link/mk2` has two fixes to its Intel HEX loader
  (its README); `tools/mk2emu/check.py` runs `ld69`'s ROM and a
  program loaded through the monitor on an emulated Mk2 (usim, checked
  out at `../usim`).
- Deferred by the milestone 4 decisions, now in milestone 9: ld65's
  `--dbgfile` and line tables in objects, `ld69 -D`, an entry point
  (`SYMBOLS`, and the address in `S9` records), other label-file
  formats (such as VICE's). The rest of the "Later" row is milestones
  5 to 7.

Notes for resuming:

- `ca69 file` assembles relocatable code and writes `file.o` (or `-o
  name`); `od69 file.o` prints it. `--dump-code` shows each statement's
  segment, address (an offset outside `.org`) and bytes instead, with
  `..` for bytes the linker fills in, and `(N bytes uninitialized)` for
  reserved space. The
  directives are `.segment`, `.import`, `.export`, the data directives
  (milestone 3, task 1) and `.res`/`.align` (task 2). Cheap locals
  and unnamed labels work (task 3; `symtab.c`), as do `.include`,
  `.incbin`, `.setcpu` and `.feature` (task 4; `input.c`), and
  conditionals, `.error`/`.warning`/`.out` and `-D` (task 5;
  `cond.c`), and macros (task 6; `macro.c`), and `.org`/`.reloc` (task
  7). Direct segments, `.importdp`/`.exportdp`/`.globaldp`/`.global`
  and address sizes in objects work in `ca69` (task 8); `ld69` checks
  them (task 9). `.assert` (task 10) and `.setdp` (task 11) work, with
  assertions and page assertions checked by `ld69`, and the Mk2 ROM
  builds to an image identical to lwlink's (task 12, `tests/link/mk2/`). `AsmOptions.setdp`
  and `dp_page` give the `.setdp` in effect at the start; the golden
  tests and most unit tests use absolute code (an implicit `.org`), set
  from `@cpu`, `@org` and `@setdp`.
- Every 6809 and 6309 instruction and operand form is assembled, and the
  golden files agree with lwasm everywhere (no `=!` overrides were
  needed). Forward references are relaxed (milestone 1, task 7): see
  "Instruction sizing and forward references".
- `ld69 -C config [-o file] file.o...` links objects into raw binary
  images (`src/ld69/link.c`), resolving imports against other objects'
  exports and the `define = yes` symbols. The end-to-end images in
  `tests/link/` are identical to lwasm's output for the same programs
  at fixed addresses.
- Command-line tests that compare output use `ca69_output_test` in
  `tests/CMakeLists.txt` (`tests/run_and_compare.cmake`); link tests
  use `ld69_link_test`, which runs in `build/tests/link` on copies of
  `tests/link/` and compares images with `cmake -E compare_files`.
- `test_encoding` compares ca69 with the golden files in
  `CA69_ENCODING_FILES`; add each new golden file there.

**Milestone 5 — done.** Planned in #41 as these tasks (decisions
under "Milestones 5, 6, 8 and 9"); all merged (#42, #43, #44, #45):

| Task | Work | Status |
|---|---|---|
| 1 | Tests compared with ca65: CPU-independent sources (data directives and symbols only) in `tests/ca65/`, the bytes ca65 and ld65 make from each committed beside it, a generator (`tools/ca65ref.py`, needing cc65, like `tools/golden.py`), and a ctest that assembles and links each with ca69 and ld69 and compares. Seeded with what ca69 has now. | merged (#42) |
| 2 | Scopes: `.scope`/`.endscope`, `.proc`/`.endproc` (a label at its start, and a new scope for cheap locals, as ca65), lookup through enclosing scopes, `a::b` and `::name`, `.export`/`.import` inside a scope (by the plain name, as ca65), `.sizeof` of a scope or `.proc` (its size in bytes); scoped names in listings, `-g` labels and the label file (qualified, `pr::inner=0x8005`). | merged (#43) |
| 3 | Data structures: `.struct`/`.union` (nested, anonymous), `.enum` (named or not), `.tag` (reserves the size, uninitialized), `.sizeof` of a structure, member or tagged label. | merged (#44) |
| 4 | Symbols and shortcuts: `.set` (`name .set value`, redefinable), `.referenced`/`.ifref`/`.ifnref`, `.code`/`.rodata`/`.data`/`.bss`, `.pushseg`/`.popseg`, `.pushcpu`/`.popcpu`. Milestone 5 done. | merged (#45) |

Task 1 comes first so the others add their comparisons as they go;
tasks 2 to 4 depend only on it, except that 3 uses 2's scopes for its
members' names (`pt::yy`). Estimates are about 150 (task 1, a developer
tool and a ctest), 550, 450 and 300 lines of non-test source.
Milestones 6 to 8 are split into tasks when each is planned.

Task 2 came to about 710 lines of non-test source (estimate 550), most
of it in `symtab.c`. Its decisions are under "Scopes as built".

Task 3 came to about 670 lines of non-test source (estimate 450),
about 370 of them the new `structs.c`. Its decisions, and its two
differences from ca65 (accepted in review of #44), are under
"Structures as built".

Task 4 came to about 320 lines of non-test source (estimate 300), and
added `.referto`/`.refto`, which the inventory had missed (the user's
decision). Its decisions, and its two differences from ca65 (accepted
in review of #45), are under "Symbols and shortcuts as built".

What milestone 5 leaves for milestone 6:

- `tests/ca65/` holds eleven sources compared with ca65; milestone 6's
  features (text and tokens) don't depend on the CPU either, so each
  task adds sources there (`tools/ca65ref.py update tests/ca65`; the
  rules are in its README).
- Lines are read as tokens from a stack of input sources (`input.c`):
  files, and macro expansions, which replay a macro's stored tokens
  (`macro.c`, `macro_call`). `.repeat` can be another kind of
  expansion, replaying its body's tokens with the counter's value, and
  `.define` a replacement of one identifier's token by its stored
  tokens as they are read. The token reader (`tokreader.c`) gives the
  parser lookahead over that stream; token functions (`.concat`,
  `.left`, `.ident`, ...) work on tokens there, before the parser.
- The scanner (`scanner.c`) makes the tokens, including character
  constants (`TOK_CHAR`); strings go into data through `emit_string`
  (`directive.c`), which `.charmap` will translate, along with
  character constants.
- Expression functions are parsed in `exprparse.c` (`parse_function`),
  where `.strat`, `.tcount`, `.match` and the like join `.strlen`.
- The directive inventory under "Milestones 5, 6, 8 and 9" lists
  milestone 6's directives, and "Text and tokens (milestone 6)" has
  its decisions.

**Milestone 6 — done.** Planned in #46 as these tasks (decisions
under "Text and tokens (milestone 6)"); all merged (#47, #48, #49,
#50):

| Task | Work | Status |
|---|---|---|
| 1 | Expansions: `.repeat`/`.endrepeat` (a counter, nesting, listed on the `.repeat` line), `.exitmacro` inside it; `.define`/`.undefine` (a layer between the input stack and the token reader, so defines are replaced everywhere, bodies included); `.definedmacro`, `.delmacro`. | merged (#47) |
| 2 | Token and string functions: `.concat`, `.left`, `.mid`, `.right`, `.string`, `.ident`, `.sprintf` (run in `asm_advance`, with constant expressions); `.strat`, `.tcount`, `.match`, `.xmatch`, `.ismnemonic`. | merged (#48) |
| 3 | Characters and how text is read: `.charmap`, `.pushcharmap`/`.popcharmap`, `.literal`, translation of strings and character constants; `.linecont`, `.localchar`, `.case` and `-i`; the text features (`string_escapes`, `c_comments`, ...). | merged (#49) |
| 4 | Small directives: `.fatal`, `.end`, `.time`, `.version`, `.addrsize`, `.debuginfo`, `.pagelength` and `--pagelength`. Milestone 6 done. | merged (#50) |

Each task adds sources compared with ca65 to `tests/ca65/`, plus unit
tests for the 6809 sides (`.ismnemonic(ldq)` on each CPU, defines in
operands, `.addrsize` of direct symbols). Task 2 needs task 1, since its
results go back into the input as expansions and its tests use defines.
Tasks 3 and 4 depend on nothing else in the milestone. Estimates are
about 500, 450, 400 and 200 lines of non-test source. Task 1 came to
about 720, of which `define.c` is about 330. Task 2 came to about 865,
of which `tokfunc.c` is about 480 (largely `.sprintf` and error
handling) and the expression functions about 210. Task 3 came to about
500, mostly the scanner's options (about 260) and the directives that
set them. Task 4 came to about 260 (estimate 200). Each task's
decisions are under its "as built" heading after "Text and tokens
(milestone 6)".

What milestone 6 leaves for the libraries (planned as milestone 7, now
milestone 8, after `tr69`):

- ca69 has all of the ca65 directives the inventory under "Milestones
  5, 6, 8 and 9" assigns to milestones 5 and 6; what is left of it is
  `.forceimport` (milestone 8) and `.dbg` (milestone 9).
- `tests/ca65/` holds sixteen sources compared with ca65, each one
  module. Milestone 8's libraries are about linking several, so its
  tests are more like those in `tests/link/` (the Mk2 ROM's modules
  there are the acceptance test: see the milestone table).
- "Libraries (milestone 8)" has the decisions so far; the library
  format is to be specified in `docs/LIBRARY.md`, as the object format
  is in `docs/OBJECT.md`.

**Milestone 7 — done.** `tr69`, translating legacy sources,
the `as9` dialect first; put ahead of the libraries and the linker
features, which became milestones 8 and 9. Planned as these tasks
(the plan merged as #51; decisions under "Translating legacy sources
(milestone 7)", which also has each task's scope and its "as built"
notes); all merged (#52, #53, #54, #56):

| Task | Work | Status |
|---|---|---|
| 1 | The library, `tr69`, and data: lines, fields and comments; names; expressions by as9's rules; the directives; `ORG` blocks as segments and `--ld-config`; instruction operands as as9 reads them, values cut down, `cpx`/`sys`, `*` in data lists; `tests/as9/` with `tools/as9ref.py` and an S-record comparison. | merged (#52) |
| 2 | Forward references and `>`; as9's errors for operand forms, and its leniencies (`#` on `lea` and long branches). | merged (#53) |
| 3 | `ca69 --dialect`: a line map in the input stack, original positions in diagnostics and the listing, `--dialect` and `--ld-config` in `ca69`. | merged (#54) |
| 4 | Parentheses (`--dialect-feature parentheses`) and acceptance: `tools/tr69check.py` (`ExBasROM.asm` against as9, `msbasic.s` against `msbasic.bin`, where comments start against as9's `w` option), the Mk2 running the real BASIC. Milestone 7 done. | merged (#56) |

Estimates were about 650, 200, 250 and 150 lines of non-test source;
built, about 1,450 (task 1 took in most of task 2's operand reading),
65, 160 and 115, plus `tools/tr69check.py` (about 400 lines of
Python). `tr69`'s user's guide, first `docs/TR69.md`, is now the
manual's chapter on it (`docs/manual/src/tr69.md`).

**Milestone 8 — done.** Libraries: `ar69`, the library format
(`docs/LIBRARY.md`), libraries in `ld69`, `.forceimport`. Planned in
#57 as these tasks (decisions under "Libraries (milestone
8)", which has each task's scope):

| Task | Work | Status |
|---|---|---|
| 1 | The library format and `ar69`: `docs/LIBRARY.md`, `src/common/libfile`, `src/ar69/` (`r`, `d`, `t`, `x`, `v`), `od69` on libraries. | merged (#58) |
| 2 | Libraries in `ld69`: by magic, ld65's search and member order, `lib(member)` names, `--lib`, `--obj`, `-L`/`--lib-path`, `--obj-path`, `LD69_LIB`/`LD69_OBJ`, `-u`/`--force-import`. | merged (#59) |
| 3 | `.forceimport`; tests of several modules compared with ld65; the Mk2 ROM linked from `mk2.lib`. Milestone 8 done. | merged (#60) |

Estimates are about 550, 350 and 80 lines of non-test source (and
task 3's part of `tools/ca65ref.py`). Task 1 came to about 840 (its
notes are under "Libraries as built (milestone 8, task 1)"), task 2 to
about 350 ("Libraries in ld69 as built (milestone 8, task 2)"), task
3 to about 45 and the tool's 90 ("`.forceimport` and acceptance as
built (milestone 8, task 3)").

**Milestone 9 — done.** Linker features and debug
information. Planned in #61 as these tasks (decisions under "Linker features
and debug information (milestone 9)", which has each task's scope):

| Task | Work | Status |
|---|---|---|
| 1 | Expressions and symbols in the configuration: `SYMBOLS`, `-D`/`--define`, `%S` with `-S`/`--start-addr` and `STARTADDRESS`, memory areas' `define`. | merged (#62) |
| 2 | Load and run addresses: `run`, `align_load`, `offset`, segment `fillval`. | merged (#63) |
| 3 | An entry point (`-e`/`--entry`) in `S9` and Intel HEX type 05; `--label-format vice`. | merged (#64) |
| 4 | Debug information in objects: `ca69 -g`'s file sizes, lines and spans, scopes and symbols; `docs/OBJECT.md`; `od69`. | merged (#65) |
| 5 | `--dbgfile`: cc65's debug file. Milestone 9 done. | merged (#66) |

Estimates are about 400, 250, 120, 500 and 400 lines of non-test
source. Task 1 came to about 850 ("Expressions and symbols in the
configuration as built (milestone 9, task 1)"), task 2 to about 280
("Load and run addresses as built (milestone 9, task 2)"), task 3 to about
140 ("Entry point and VICE labels as built (milestone 9, task 3)"), task 4
to about 1,300 ("Debug information in objects as built (milestone 9,
task 4)"), task 5 to about 650 ("The debug file as built (milestone 9,
task 5)").

**Milestone 10 — done.** Documentation: the user's manual, in
Markdown with mdBook, and man pages. Planned in #67 as these tasks
(decisions and estimates under "Documentation (milestone 10)"); its
five questions were settled in review of #67.

| Task | Work | Status |
|---|---|---|
| 1 | The book and its tools: `docs/manual/`, the theme, the `manual` target, `tools/manual-pdf.py`, `ci.yml`'s paths, `docs/TR69.md` moved in. | merged (#68) |
| 2 | Installing: CMake `install()` rules, a `README.md`, the chapter on installing. | merged (#69) |
| 3 | ca69, part 1: usage and options, syntax, instructions and operands, expressions; the options test. | merged (#70) |
| 4 | ca69, part 2: symbols and scopes, segments, macros, conditionals, structures, text and tokens, listings and debug information, what differs from ca65. | merged (#71) |
| 5 | ca69, part 3: the directive reference; the keywords test. | merged (#72) |
| 6 | ld69: usage, options, the configuration, outputs, libraries, map, label and debug files, what differs from ld65. | merged (#73) |
| 7 | ar69, od69 and tr69; the appendices; the man pages. | merged (#74) |
| 8 | Getting started on a small 6809 board, its project built by ctest. Milestone 10 done. | merged (#75) |

The manual is 32 pages of HTML and a PDF of 139 pages, with 34
tests that keep it true to the tools: every option of each tool in its
chapter and man page, every keyword in the directive reference, and
the output of every complete example. Each task's notes are under its
"as built" heading after "Documentation (milestone 10)", with its size
against the estimate; the chapters came to less Markdown than
estimated (about 3,900 lines against 5,200), since each part could
point to what the parts before it had said. Building it turned up a
fix to make in `ld69` (`-D`, made in #95; under "Fixes made" below) and a
chapter's example that had gone out of date (`tr69`'s `hello.cfg`).

**Milestone 11 — done.** An `a09` dialect for `tr69` and `ca69
--dialect`, for the CoCo's ROM sources, with the CoCo's
getting-started chapter. Planned in #76 as these tasks (decisions and
estimates under "The a09 dialect (milestone 11)"); its four questions
were settled by the user, as proposed, after #76 merged.

| Task | Work | Status |
|---|---|---|
| 1 | The dialect's text: lines, names, numbers, expressions, directives, `-D` and conditionals, several files and `END`; `tests/a09/`. With the sizes, which reach all 14 images. | merged (#77) |
| 2 | `ca69 --dialect a09` with `-D`; the `tr69` chapter's description of the dialect, with its gaps, and the man pages. | merged (#78) |
| 3 | Acceptance: `tools/cocorom_check.py`, the 14 images against their SHA-1s. | merged (#98) |
| 4 | Getting started: Extended BASIC on the CoCo, under XRoar. Milestone 11 done. | merged (#99) |

**Milestone 12 — done.** The `asmb` dialect, for TSC's FLEX
assembler, and FLEX binaries from `ld69`. Planned in #80 as these
tasks (decisions under "The asmb dialect (milestone 12)"); its five
questions were settled by the user, all as proposed but long names,
which keep their spelling (revised in task 2: a use is written as its
definition is spelled, with a warning).

| Task | Work | Status |
|---|---|---|
| 1 | ld69's FLEX binaries (`format = flex`), `image_compare`, `tools/asmbref.py` (ASMB in flexemu), the first `tests/asmb/`; ASMB's behavior checked. | merged (#81) |
| 2 | The dialect's text: lines, names, numbers, expressions, directives, `LIB`, `RPT`, conditionals, `&A`–`&C`, `END`'s transfer address. | merged (#82) |
| 3 | Instructions and sizes as ASMB makes them, the 6800/6801 and convenience mnemonics. | merged (#83) |
| 4 | Macros, expanded by tr69. | merged (#100) |
| 5 | `ca69 --dialect asmb`, the manual, and `tools/flexcheck.py`, the acceptance. Milestone 12 done. | merged (#101) |

**Milestone 13 — done.** A VS Code extension for ca69 sources and
ld69's configuration files, and `cl69`, a driver for ca69 and ld69.
Taken up before milestone 12's remaining tasks, at the user's
request. Planned in #86 as these tasks (decisions under "The VS Code
extension and cl69 (milestone 13)"); its five questions were settled
by the user, as proposed, after #86 merged.

| Task | Work | Status |
|---|---|---|
| 1 | The extension: both languages and grammars, `.cfg` detection, folding, problem matchers, their tests and CI; the manual's chapter. | merged (#87) |
| 2 | Editor help for sources: hover, completion, outline, go-to-definition. | merged (#91) |
| 3 | Editor help for configurations (split from task 2). | merged (#92) |
| 4 | `cl69`, with ca69 and ld69 as library calls; its chapter and man page. | merged (#93) |
| 5 | The extension's build tasks, run by cl69. Milestone 13 done. | merged (#94) |

**Open PRs** (2026-12-03): none.

The last to merge, #103, added `tools/provenance.py`, which checks
that nothing in the repository was copied from the reference sources
(the legacy sources, the other assemblers' and emulators' C, cc65's
documentation): the first item of the checklist for making the
repository public, under "Making the repository public" in
`CLAUDE.md`, where its results of 2026-12-03 (nothing to fix) are
recorded. Before it, #102 gave the VS Code extension its icon: the
6/9 monogram, "69" with the 9 being the 6 (Space Grotesk Bold's,
outlined) turned half a turn, white and orange on navy, chosen by the
user from four concepts. `editors/vscode/images/icon.svg` is its
source and `icon.png` its rendering for the Marketplace (`CLAUDE.md`
says how). Before it, #101 was milestone 12, task 5 (`ca69 --dialect
asmb`, the manual, `tools/flexcheck.py`), which finished the
milestone: all 31 sources ASMB assembles give its binaries, and ld69's
`CPUTEST.CMD` passes in flexemu. Before it, #100 was milestone 12,
task 4 (the asmb dialect's macros). Its one open decision, that a parameter a call
leaves out is empty with a warning (ASMB puts in leftover text; see
"The asmb dialect's macros as built"), stands: the user merged it
without comment. Before it, #99 was milestone 11, task 4 (getting
started on the CoCo), which finished the milestone; before it, #98,
task 3 (`tools/cocorom_check.py`, the acceptance check). Before them,
#96 and #97 (under "Fixes made"), and before them #95, which made `ld69 -D` take its definition
in the same word and a name alone (issue #85; under "Fixes made").
Before it, #90 added the release check:
`.github/workflows/release-check.yml` (GCC and Clang, Release and
RelWithDebInfo, started by hand) and `tools/linux-ci/check.sh
--release`, with the steps before a release under "Releasing" in
`CLAUDE.md`. Its workflow hasn't run yet; it runs at the user's word,
before a release.

**Next:** no milestone is planned after 13 and 12, both done. What
comes next is the user's to choose: making the repository public (the
checklist in `CLAUDE.md`, whose remaining items are decisions for the
user), a release (see "Releasing" in `CLAUDE.md`), or a new
milestone.

**Fixes made** (outside the milestone's tasks):

- **An LEA's extended indirect, `[n16]`** (issue #79, merged in #84).
  The a09 dialect takes `LEAX [$1234]` and the like, as a09 1.68 does.
  The as9 dialect keeps its error ("needs an indexed operand"): as9
  itself rejects the form ("Indexed Addressing Required", `do9.c`,
  which takes only an operand with a comma for an LEA), so
  `cputest.txt`'s `LEAY [REG161]` builds with the a09 and asmb
  dialects but not as9's.
- **Warnings of optimized GCC builds, and a hang on long a09 names**
  (merged in #88). GCC 13 to 15 warn about two places in tr69 only
  when optimizing, which CI's Debug builds don't show; one of them
  was a real hang, on a09 names of 256 characters or more. It led to
  issue #89, under "Fixes to make", and to the release check (#90).
- **`ld69 -D` as `ca69 -D`** (decided by the user, 2026-11-25; issue
  #85, merged in #95). `-D` takes its definition in the same word,
  `-DNAME=VALUE`, as ld65 2.19 does, as well as in the next; and a
  name alone, `-DNAME` or `-D NAME`, as the value 0, as `ca69` does.
  ld65 rejects a name alone ("Invalid definition: 'S'"), so that is
  ld69's own, listed in the manual's differences from ld65. `-L`
  still takes its directory in the next word only.
- **a09's names are their first 32 characters** (decided by the user,
  2026-12-03; issue #89, merged in #96). The a09 dialect finds a name
  by its first 32 characters, as a09 1.68 does: a use spelled
  otherwise than its definition is written as the definition is, with
  a warning, two definitions a09 takes as one name are an error, and
  so is a `SYMLEN` below 32 (see "The a09 dialect (milestone 11)").
- **`@vscode/vsce` 4** (merged in #97). Packaging warned that 3.9
  wasn't the latest; vsce 4 needs Node.js 22 or later, which CI and
  `tools/linux-ci` already used, so the extension's stated minimum is
  now 22, not 20.

**Fixes to make** (outside the milestone's tasks; each a small PR of
its own, when the user says): none at present.

## Open questions

None at present. Settled before: milestone 13's five, after #86
merged, under "The VS Code extension and cl69 (milestone 13)" (each
marked "decided"); milestone 12's five, before its
plan's PR, under "The asmb dialect (milestone 12)" (each marked
"decided"); milestone 11's four, after #76
merged, under "The a09 dialect (milestone 11)" (each marked
"decided"); milestone 10's five, in review of
#67, under "Documentation (milestone 10)" (each marked "decided");
milestone 9's four (the entry point, modification times and address
sizes in the debug file, `.dbg`) in review of #61, under "Linker features and debug information
(milestone 9)"; modification times in libraries in review of #57
(left out; see "Libraries (milestone 8)"). Parentheses in the `as9` dialect were settled when
milestone 7 was designed: see "Translating legacy sources (milestone
7)". The label-file formats and `--bin-include-dir` were settled in
review of #32: see "Milestone 4 outputs".
