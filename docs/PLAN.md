# ca69 — 6809/6309 Cross-Assembler and Linker: Plan

This is the design of ca69's tools and the record of the decisions
behind it: what each feature does, why, and where it differs from ca65
and ld65, which ca69 and ld69 follow unless this says otherwise. The
user's manual (`docs/manual/`) describes the tools for their users;
this document is for those working on them. "Current status" says what
is done and what comes next.

## Goals

- A cross-assembler for the Motorola 6809 and Hitachi 6309 that accepts
  **ca65 syntax** (directives, expressions, macros, symbol scoping), with
  standard Motorola/Hitachi syntax for instruction operands.
- Assembler output is **relocatable object files**, linked by a separate
  **ld65-style linker** driven by a configuration file.
- Written in **C11**, built with **CMake**, tested with **ctest**.

## Tools

| Tool   | Role |
|--------|------|
| `ca69` | Assembler: source → object file (+ optional listing) |
| `ld69` | Linker: object files + config → binary, S-records, Intel HEX or FLEX binary; map, labels, debug file |
| `od69` | Object file and library dumper (like `od65`) |
| `ar69` | Librarian; the linker pulls only the members it needs |
| `tr69` | Translator of legacy sources (as9, a09, ASMB) to ca69's syntax |
| `cl69` | Driver: assembles and links in one command (like `cl65`) |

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
`.feature lt_gt_bytes -` switches back; `--feature lt_gt_bytes` on the
command line. The setting applies from the directive onward, through
`.include`d files; macros are re-parsed at expansion, so the mode in
effect at expansion applies. `.lobyte()` / `.hibyte()` work in both
modes.

**Size prefixes** work in both modes, in the same positions as the
operators, and are the only way to force sizes in byte mode:

| Prefix | Equivalent | Applies to |
|---|---|---|
| `dp:` / `ext:` | `<` / `>` | memory operands (direct / extended) |
| `b5:` / `b8:` / `b16:` | `<<` / `<` / `>` | indexed and PC-relative offsets |

A memory prefix on an indexed operand, or an offset prefix on a memory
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
  indirect offset, so small indirect offsets use 8 bits.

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

**In the source.**

- A segment may be declared with the direct address size:
  `.segment "DPVARS": direct` (or `: absolute`). A later `.segment` for
  the same name may omit the attribute; a different one is an error.
  `CODE` is absolute, as in ca65. A segment's first `.segment` without an
  attribute makes it absolute.
- Symbols carry an address size (direct or absolute), named `direct` and
  `absolute` throughout (case-insensitive, with `dp` and `abs` as short
  forms); ca65's `zp`, `zeropage` and `.globalzp` aren't accepted.
- A value's address size: a constant is direct from 0 to 255; a
  link-time base plus or minus a constant has the base's (a direct
  import, or a direct segment's start, so labels in direct segments are
  direct); anything else has none. ca65 also calls `v*2` zeropage when
  `v` is; ca69 doesn't. Labels in an `.org` region are constants, so a
  direct segment's `.org` labels are direct only below $100.
- `.import` declares absolute; `.importdp`, direct. `.export` and
  `.global` declare nothing; `.exportdp` and `.globaldp`, direct. A
  `name: direct` or `name: absolute` in any of these lists overrides the
  directive's default, as in ca65 (`.importdp m: absolute` is absolute).
  Declaring a symbol both sizes is an error naming both declarations.
- `.global name` is an export if the file defines `name`, an import
  otherwise, decided once all input is read, before layout (so
  instructions using an undefined `.globaldp` symbol get direct
  addressing). `.export name = expr` defines and exports in one
  statement, and so do `.exportdp`, `.global` and `.globaldp`; ca65
  2.19 accepts `=` only with `.export` and `.exportzp`.
- An export's address size is the declared one, or else its value's
  (absolute if none). Exporting as direct a symbol whose value is
  absolute is an error after layout; ca65 only warns. A value with no
  address size (`.lobyte(f)`) can't be checked and is exported as
  declared.
- A memory operand known only at link time gets direct addressing when
  its value is direct, and extended otherwise, with a fixup; the
  **linker** computes the operand byte. Forward references included:
  relaxation starts at the direct form, so `lda v` before a direct
  segment defines `v` is direct (ca65 uses absolute there, with a
  warning).
- Setting the DP register is the programmer's responsibility.
  Linker-defined symbols (`__DPVARS_RUN__` with `define = yes`) let code
  do `lda #.hibyte(__DPVARS_RUN__)` / `tfr a,dp`.

**In the linker.**

- Same-named direct segments from different objects are concatenated,
  as with any segment. A segment's address size is its first object's;
  each object that disagrees is an error naming it and that first object
  ("b.o: segment 'DPVARS' is absolute, but it's direct in a.o"). ld65
  says only "Type mismatch for segment".
- The configuration has no segment type for direct (ld65's `type = zp`
  also means uninitialized): direct is about addressing, initialized or
  not is `type`, and a direct segment may be `rw` or `bss`.
- The page rule: a direct segment may start anywhere but its first and
  last bytes, alignment gaps included, must be in the same 256-byte page;
  otherwise an error at the segment in the config, giving its addresses.
  ld65 has no such check (on the 6502 zeropage is one page anyway). The
  operand byte is the low byte of the symbol's address; `align = $100`
  gives page alignment when wanted.
- An import declared direct that an absolute export resolves is a
  warning at the import, with a note at the definition, as in ld65: it
  is correct only if the export's page is the one DP holds, which
  `.setdp` assertions check. Importing a direct export as absolute is
  fine.
- The config's symbols (`__NAME_LOAD__`, `__NAME_RUN__`,
  `__NAME_SIZE__`) are absolute, even for a direct segment, as in ld65:
  they are mostly immediate values (`lda #>__DP_LOAD__`). A direct
  import of one gets the warning.

### `.setdp`

- `.setdp "SEGNAME"` declares which direct segment DP is assumed to
  address from that point on; `.setdp page` declares a page number from
  0 to 255, a constant known when the line is read. lwasm keeps the low
  byte of any constant, so its `setdp $2000` silently means page 0; ca69
  reports it, suggesting `$20`.
- **Default:** until a `.setdp` appears, the assembler assumes DP = 0
  (the register's value after reset; the same default as lwasm and most
  Motorola assemblers), so `lda $10` uses direct addressing. The default
  creates **no** linker assertions, so code that uses a direct segment
  placed elsewhere without any `.setdp` still links. Only an explicit
  `.setdp` creates assertions, and there is no way back to the default:
  `.setdp 0` is an explicit page.
- Under `.setdp page`, an absolute address known while assembling and in
  that page gets direct addressing (lwasm-style); constant direct
  operands are checked while assembling, and every link-time direct
  reference (a direct symbol, `<expr`, or an instruction that has only
  direct addressing) gets a **page assertion** checked by `ld69` after
  placement (see "Object file format").
- Under `.setdp "SEG"`, absolute addresses get direct addressing only
  when forced (or for instructions that only have it), since the page
  isn't known, and every direct operand, constant or not, gets a page
  assertion for SEG. A segment of this file that a `.setdp "SEG"` names
  must be direct (checked once the source is read), and `ld69` checks it
  too.
- `.setdp` holds from where it appears, through included files, and in
  a macro expansion as it is when the macro is called. Each operand that
  may be direct keeps the `.setdp` in effect where it was written
  (`AsmDp` in `Sizable` and `Fixup`), so relaxation and fixups resolved
  later use the right page. Assertions go to the object in order of
  source position.
- `ld69` reports a failed page assertion at the operand: "address $2105
  is not in the direct page of 'DPVARS' ($2000-$20FF)" (or without a
  segment, as ca69 says for a constant). A segment named by `.setdp`
  that isn't in the configuration, or isn't direct, is reported once per
  object.

### Instruction sizing and forward references

Three kinds of operand have a size the assembler chooses: memory
operands (direct or extended), indexed offsets (none, 5, 8 or 16 bits)
and PC-relative offsets (8 or 16 bits). Branches are not sized
automatically; `bra` and `lbra` are separate instructions.

**Relaxation within each source file** (lwasm-like rather than ca65's
decide-once model), so that forward references such as `leax table,pcr`,
very common in position-independent 6809 code, get the smallest form
without being forced by hand.

- An instruction whose operand value is known when it is read gets its
  size then. One whose value isn't known yet becomes a *sizable
  fragment* holding its forms, smallest first; a PC-relative operand is
  also sizable when its own address isn't known. Sizes forced by the
  programmer are never changed; a forced size that doesn't fit is an
  error.
- Labels after the first sizable fragment record their fragment and
  offset, and `*` becomes a hidden label at the statement. Layout gives
  each fragment an address and enlarges any sizable instruction whose
  value doesn't fit, repeating until nothing grows. All segments relax
  in one loop, since a constant used in one segment can depend on sizes
  in another. Sizes only grow, so layout terminates. Constants that
  depend on provisional values are evaluated afresh in each pass;
  errors during passes aren't reported, only the final values are
  checked.
- Relaxation resolves constants defined anywhere in the file,
  differences between labels in the same segment, and PC-relative
  targets in the same segment. Values known only at link time (imports,
  labels in other segments, absolute addresses of relocatable labels)
  get the largest form, except that direct symbols use direct
  addressing.
- Consequences: expressions that depend on code size (`end - start`)
  are known only after layout. Data directives may use them, but `.if`,
  `.res` counts and other places that need a constant while parsing may
  not, as in ca65. Listings are produced after layout. Objects contain
  final sizes; the linker does no relaxation.
- Because sizes never shrink, an operand whose value moves back toward
  zero during layout (a constant plus a growing distance, or `C,PCR`
  with a constant target) can keep a 16-bit form where 8 bits would fit:
  correct, not always minimal (about 1 program in 200 in random tests).
  Accepted, with no shrink pass; a forced `<` gives the short form where
  it matters. A shrink pass could be added inside `layout()` later
  (save lengths, try smaller forms, regrow, keep only if consistent), as
  long as nothing acts on layout-dependent values during a pass and
  termination relies only on sizable instructions growing (alignment
  padding can already shrink).
- `.align` whose address isn't known when it is read is a fragment too,
  its padding worked out in each pass. `.res` with a known count has a
  fixed length; it is a fragment only when uninitialized. After layout,
  each segment lists its runs of initialized bytes. Running past $FFFF
  because instructions grew is reported after layout, at the first
  statement that crosses it.
- lwasm differs: since lwtools 4.14 its default (`forwardrefmax`) gives
  every forward reference the largest form. With `noforwardrefmax` it
  relaxes, but not always to the smallest form, and lwasm 4.23 can emit
  wrong code (an operand that was direct while its label was below $100
  stays direct after the label moves past $FF). So ca69's layout is
  checked against lwasm by forcing ca69's chosen sizes in lwasm's input,
  not by comparing the two layouts.

### Statements and operand values

- A line is `[label:] [mnemonic [operand]]` or `name = expression`
  (`:=` is accepted too). As in ca65, an identifier at the start of a line
  that is a mnemonic of the selected CPU is always an instruction, so
  such a name can't be defined there as written; `::name:` or
  `::name = ...` defines it, and in operands and expressions it is an
  ordinary name. Register names are ordinary names everywhere.
  Mnemonics are case-insensitive; symbol names are not.
- A `=` constant whose expression refers to symbols defined later keeps
  the expression and is evaluated when first needed; circular definitions
  are errors. `*` in it means the address of the defining statement.
- Operand ranges: 8-bit operands accept -128 to 255; 16-bit operands
  -32768 to 65535. lwasm doesn't check 16-bit values; ca69 reports them,
  with no option to turn the check off. Truncate with `.loword()` or
  `& $FFFF`.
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
  `a && (!b)`), and `&&` and `||` evaluate both sides.
- The parser hands each symbol reference (`name`, `a::b`, `::name`,
  `@local`, `:+`) to a callback that returns a handle, so the symbol table
  is separate. Evaluation reports a value as known, unknown (depends on
  an undefined symbol or the program counter), link time, or an error.

### Segments and relocatable values

- `.segment "NAME"`; code before any `.segment` is in `CODE`, as in ca65.
  Segment names are identifiers, as in ca65 and ld65 configs. Each
  segment (`AsmSegment`) has its own code, fragments, fixups and program
  counter. A label before a directive belongs to the segment current
  before it, so `l: .segment "DATA"` defines `l` in the old segment, as
  in ca65.
- Directives are case-insensitive and dispatched by name from a table in
  `directive.c`; any other `.name` at the start of a statement is
  "unknown or unsupported directive".

**Relocatable values.** An expression evaluates to a *linear form*: a
constant plus up to four terms `coefficient × base`, where a base is a
segment of this file (its hidden `SYM_SEGMENT` symbol) or an imported
symbol, as in ca65. A label in a relocatable segment is `segment +
offset`.

- No terms: a constant. So `end - start`, `bra label` and `label,PCR`
  within one segment are known at assembly time, and range errors are
  reported then.
- Anything else is known only at link time: the operand becomes a fixup
  and its expression goes into the object as a tree, which the linker
  evaluates whatever its operators (`.hibyte(label)`, `label * 2`). `+`,
  `-`, negation and multiplication by a constant combine terms; any
  other operator on a value with terms, or more than four bases, makes
  it a link-time value. Division by a constant zero is an error at
  assembly time even when the dividend is a link-time value.
- An equate whose value isn't a constant keeps its expression and is
  evaluated each time it is used.
- A relative operand's target (branches, `n,PCR`) is known while
  assembling only if its only term is the operand's own segment, with
  coefficient 1; anything else, including a constant address from
  relocatable code, is left for the linker.
- Link-time fixups have their bytes left as 0 and their range checks are
  the linker's, including the direct-page checks, which become linker
  assertions (see "`.setdp`").
- `*` in relocatable code is always a hidden label at the statement.
- An imported symbol is a link-time base, so `jsr f` takes the extended
  form and `g - f` is left for the linker. Importing twice is allowed
  (as in ca65). Errors: importing a symbol that is defined or exported,
  defining or exporting one that is imported, and exporting one that is
  never defined.

**Absolute code.** `AsmOptions.absolute` and `org` are options for an
implicit `.org org` at the start of `CODE`, used by golden and unit
tests; the command line has no `--org`. `--dump-code` prints addresses,
which outside `.org` regions are segment offsets, and `..` for bytes the
linker fills in.

### Milestone 3 directives

**Input files** (checked with ca65 2.19):

- `.include "file"` reads the file's lines next; `.incbin "file"[,
  start[, size]]` emits its bytes, from `start` (0 to its length) for
  `size` bytes (to its end by default); both constants known when the
  line is read.
- A file name that isn't absolute is looked for in the directory of
  each file being read, innermost first, then in each `-I` directory
  (`--include-dir`) in order, as ca65 does; `.incbin` uses
  `--bin-include-dir` (see "Milestone 4 outputs"). The working directory
  isn't searched unless it is one of those. Names starting with `./` or
  `../` get no special treatment (checked to agree with ca65 2.19 on the
  same file tree).
- Includes may be nested 32 deep, which stops a file that includes
  itself (ca65 runs out of open files instead).
- Each file is read whole, and its tokens come from a stack of scanners
  under the token reader (`input.c`).
- `.feature` takes a list, `name [+|-]`, as ca65 does; unknown features
  are reported as not supported.

**Data directives.**

- `.byte` (`.byt`): values from -128 to 255; a string gives its
  characters' bytes (through `.charmap`).
- `.word` and `.addr`: 16 bits, **big-endian** as the 6809 reads them
  (ca65's are little-endian because the 6502 is), -32768 to 65535.
  `.dbyt`, ca65's big-endian word, is a synonym. `.dword`: 32 bits,
  big-endian. No little-endian directive until something needs one.
- `.lobytes`, `.hibytes`: the low or high byte of each value.
- `.asciiz`: the strings' bytes, then one 0 after the last
  (`.asciiz "ab","c"` is `61 62 63 00`, as in ca65).
- In a list, `*` is the address of the value it is in, not of the
  statement (`.word *, *` at $1000 is $1000, $1002, as in ca65). A
  string is a value of its own: `.byte "a"+1` is an error, as in ca65.
- `.res count[, fill]`: `count` a constant known when the line is read,
  0 to 65536. Without `fill` the space is uninitialized, as in ca65.
- `.align n[, fill]`: `n` a power of two from 1 to $10000. Pads to a
  multiple of `n` from the segment's start and raises the segment's
  alignment to `n`. Without `fill` the padding is uninitialized.
- No Motorola names (`fcb`, `fdb`, `fcc`, `rmb`); macros can supply
  them.

**`.org`.** As in ca65: `.org addr` makes the addresses of the code that
follows absolute, starting at `addr`, and `.reloc` returns to
relocatable addresses (continuing after the region's bytes). The bytes
stay in the current segment, which the linker places like any other:
`.org` changes only the addresses code is assembled for (code copied to
RAM to run). Labels in an `.org` region are constants, so objects need
no absolute segments; code goes at a fixed address by placing its
segment with `start =` in the config. Nothing checks that a segment is
placed where its `.org` says, since copied code would fail such a
check. lwasm's placing `org` doesn't fit the ld65 model.

- **Each segment has its own region**, as with ca65's `.feature
  org_per_seg`. ca65's default `.org` is global (after `.org $8000` in
  `CODE`, `DATA` continues at `CODE`'s absolute PC), which the user
  judged a trap: this is the one place ca69 deliberately departs from
  ca65's default. `.feature org_per_seg` is accepted, as already on;
  turning it off is an error.
- `.org addr` takes a constant known when the line is read, 0 to $FFFF.
  A label on the `.org` line is at the address before it, as in ca65.
  Code past $FFFF in a region is an error (ca65 allows it, having 24-bit
  addresses).
- `.align` in a region pads to a multiple of the address, and doesn't
  raise the segment's alignment (ca65 raises it).
- Branches and PC-relative operands within a region are resolved by
  `ca69`; between a region and relocatable code they are left for the
  linker, as `target - address of the next byte`.
- Each fragment records whether it is in a region; layout tracks each
  fragment's offset in the segment and its address separately.

**Cheap locals and unnamed labels.** As in ca65 (checked with 2.19):

- A cheap local's scope runs from one definition of an ordinary symbol
  to the next: a label, and also a `=` constant. A cheap local before
  the first one is an error. A cheap local can be a constant (`@x = 5`);
  that doesn't start a scope, nor does `.import`, nor `-D`. Scopes don't
  depend on segments.
- A macro expansion doesn't start a scope: a cheap local in a macro body
  clashes with one of the same name around the call. Macros use
  `.local` or unnamed labels.
- A constant's expression is read before the constant is defined, so
  `c = @x` refers to the `@x` of the scope before `c`. A label is
  defined before the rest of its line, so `l: bra @x` refers to `l`'s
  scope, and `: bra :-` branches to itself.
- `:` defines an unnamed label; `:+` and `:-` refer to the next and
  previous one, `:++` and `:--` to the one after that, and so on. A
  missing one is an error at the reference (after reading, for forward
  ones).
- Neither can be exported or imported. ca65's warning for an unnamed
  label that nothing refers to is left out.

**Conditionals.** (`cond.c`; checked with ca65 2.19.)

- `.if expr` needs a constant known when the line is read; a symbol not
  yet defined is an error, not false. `.elseif`, `.else` and `.endif` as
  in ca65. As in ca65, `.if .defined(c) && c > 1` is an error when `c`
  isn't defined, since `&&` evaluates both sides.
- `.ifdef name` and `.defined(name)` (also `.def`): the name is defined
  (a label or constant, not an import, as in ca65) at that point in the
  file. Testing a name makes no reference to it. `.ifndef` is the
  opposite, for include guards. Cheap locals can be tested. `.ifconst
  expr` / `.ifnconst expr` and `.const(expr)`: whether its value is a
  constant known at that point (a relocatable address isn't).
- A conditional must end in the file (or macro expansion) it starts in;
  one left open is an error at its `.if`. Each file ends with its own
  end-of-file token so this can be checked.
- Lines in a branch that isn't assembled are skipped unread, except that
  a conditional directive at the start (or after a label) keeps track of
  nesting.
- `.error "msg"` and `.warning "msg"` report the message at the
  directive; `.out "msg"` prints it on standard output.
- `-D name[=value]` (also `-Dname`) defines a constant before the first
  line: 0 without a value, as in ca65, otherwise decimal, `$hex` or
  `0xhex`, optionally negative.
- Not planned: ca65's CPU conditionals (`.ifp02` and so on).

**Macros.** (`macro.c`; checked with ca65 2.19.)

- `.macro name [param, ...]` ... `.endmacro` (`.endmac`); `.exitmacro`
  (`.exitmac`) leaves an expansion early and closes the conditionals
  opened in it. `.mac` is accepted too.
- The body is stored as tokens and replayed at each call, with
  parameters replaced by the call's argument tokens (`m 1+1` with
  `.byte p * 2` gives 3), so the `<`/`>` mode at expansion applies.
- Arguments are separated by commas; `{...}` groups an argument that
  contains commas and is taken off; parentheses don't group. More
  arguments than parameters is an error. `.paramcount` counts the
  arguments written, empty ones included (0 for `m`, 2 for `m 1,`, 3
  for `m ,,`); missing ones are empty. `.ifblank`/`.ifnblank` take the
  rest of the line, `.blank(...)` the tokens in its parentheses; `{}`
  alone is blank.
- `.local name[, ...]` lines can be anywhere in the body and apply to
  all of it; each call gets its own copy (`name#n`, which no source can
  write).
- Macro names are case-sensitive, like symbols. A macro named like a
  mnemonic of the selected CPU or a directive is an error, as in ca65. A
  macro name at the start of a line is always a call (with macro `m`,
  `m: nop` is a call with too many arguments).
- A label before a call (`l: m`) is defined at the call. Macros may call
  other macros; more than 256 nested expansions is an error. A macro
  can't be defined inside another; one in a branch that isn't assembled
  isn't defined.
- An `.include` in a macro body is looked for from the files being read
  at the call.
- Diagnostics inside an expansion name the line in the body, with a note
  at the call (a context hook in `diag` while the input stack is live;
  errors found after reading are at the body's line without the note).
- `.define`, `.delmacro`, `.repeat`, `.match` and `.xmatch` are in "Text
  and tokens (milestone 6)"; `.macpack` isn't planned.

**Assertions.** `.assert expr, action[, "message"]` with ca65's actions
(matched ignoring case): `error` and `warning` are checked by `ca69`
when `expr` is a constant and by `ld69` otherwise; `lderror` and
`ldwarning` always by `ld69`, even with a constant value, as in ca65.

- `ca69` checks them once the whole source is read and laid out, as
  ca65 does, so a constant defined after the `.assert` and a difference
  of relaxed labels count as constants.
- Messages are at the start of the expression, "file:line:col: error:
  message" (ca65 and ld65 give only the line), with "assertion failed"
  when there is no message or an empty one (ca65 prints the empty
  message).
- `ld69` checks every object's assertions in order, after the fixups,
  and reports every failure (ld65 stops at the first failed error). A
  failed warning doesn't fail the link.

### Object file format

The specification is `docs/OBJECT.md`, the implementation
`src/common/objfile.c` (the in-memory `ObjFile`, shared by the
assembler, linker and `od69`).

**Encoding.** Binary, little-endian, fixed-width u8/u16/u32 fields (no
variable-length integers: files are small, and a fixed layout is easier
to debug). A header (magic `CA69`, major and minor version) and a
section directory (id, offset, size); readers skip sections they don't
know. A minor version adds sections; a major version is incompatible,
and readers reject other majors. All strings are in one string section,
referenced by index. Until the format is published it changes in place
and stays version 1.0.

**Why a format of our own**, with ld65's overall structure:

- **lwtools (LWOBJ16)**, the only one with 6809 users, can't carry what
  the plan needs: no source positions, 16-bit integers in expressions,
  no alignment, no address sizes, no range-check kinds, exports only as
  section offsets, no assertions, and no room to extend. Each would be a
  ca69-only extension, and then the files wouldn't be lwtools objects
  anyway. If interoperating matters later, `ld69` could read LWOBJ16 as
  an additional input.
- **ca65/ld65's** is closest in content, and ours borrows its structure,
  but adopting it buys little (using ld65 on our objects, which `ld69`
  replaces); it is an internal format re-versioned with cc65 releases,
  and its address sizes and fragment kinds are the 6502's.
- **o65** is a relocatable executable format with four fixed segments
  and no expression trees or range checks: a poor fit for ld65-style
  linking.

**Segment contents.** Each segment is its size, a list of initialized
runs (offset, bytes; bytes in no run are uninitialized, so `.res` costs
nothing), and a list of fixups (offset, kind, expression, source
position), rather than ld65's stream of fragments: easier to write,
dump and apply. Adjacent runs are joined, so `od69` shows each stretch
once, and uninitialized ranges as `XXXX-YYYY: uninitialized`. A segment
also records its name, alignment (the largest `.align`, or 1) and
address size.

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
become ordinary expressions, `target - (segment + offset of the next
byte)`, so the linker has no notion of a program counter: `WRAP16` for
16-bit offsets, and for 8-bit ones `SBYTE` of `((d + $8000) & $FFFF) -
$8000`, so they wrap around 64K as when the assembler resolves them.

**Expressions.** Prefix order, one u8 node tag then its operands:
constant (i32), import (index), segment (index of one of this object's
segments: where this object's piece of it is placed), and the operators
of `ExprOp`. Labels are written as `segment + offset` and `=` constants
are substituted, so the object needs no local symbols for linking; an
expression with a linear form is written as that (`(+ [CODE] 3)`,
`(- g f)`). Operator nodes carry no positions; the decoder gives every
node its fixup's or export's position, where link-time errors are
reported. Expressions nest at most 1000 deep.

**Symbols and other contents.** Imports (name, address size, position)
that an expression uses, in order of first use (unused `.import`s are
left out, as in ca65); exports (name, address size, expression,
position) in source order. Source file names are stored as given on the
command line, for diagnostics; the decoder registers them with
`srcfile_add`, so the linker's messages name file and line like the
assembler's. Later sections add assertions, local symbols, line tables
and debug information (milestones 3, 4 and 9).

**Assertions** are a section of their own. Each entry has a kind, an
action (error or warning), a position, and the kind's operands: kind 1,
an expression that must not be 0 and a message (empty for "assertion
failed"); kind 2, for `.setdp`, an address expression and a page (a
constant, or a segment's name). The page check is its own kind because
`.setdp "SEG"` may name a segment this object has no bytes in, and an
object's expressions can only refer to where its own piece of a segment
is placed (for an empty piece, possibly just past the end, in the next
page). Naming the segment lets `ld69` use the segment's start.

**Reading and writing.** The decoder reads sections in dependency order
whatever their order in the file, rejects anything the spec doesn't
allow ("not a valid object file"), and checks counts against the
section's size before allocating. `ca69` writes segments that have
bytes or that an expression refers to, in the order the source first
uses them (`CODE` left out when empty), and writes nothing after an
error or with `--dump-code` or `--dump-tokens`. `od69` prints objects
with `obj_print` (`objprint.c`), expressions in prefix form, imports by
name and segments as `[NAME]`.

### Linker (`ld69`)

- ld65-style config: `MEMORY`, `SEGMENTS`, `FILES`, `SYMBOLS`,
  `FEATURES`.
- Concatenates same-named segments, places them in memory areas, enforces
  alignment and the direct-page rule, resolves symbols, evaluates fixup
  expressions with range checks, and evaluates assertions.
- Outputs: raw binary, Motorola S-records, Intel HEX and FLEX binaries;
  map file, label file and debug file.

**The config** (`config.c`), in ld65's syntax:

```
MEMORY {
    ROM: start = $8000, size = $8000, file = %O, fill = yes, fillval = $FF;
}
SEGMENTS {
    CODE: load = ROM, type = ro;
    DATA: load = ROM, type = rw, align = $100, optional = yes;
}
```

- `MEMORY`: `start`, `size`, `file` (a string, `%O` for `-o`'s name,
  `""` for no output; without `file` an area goes to `%O`), `fill`,
  `fillval`, `type`, and milestone 9's attributes. A memory area must
  fit in 64K.
- `SEGMENTS`: `load`, `type` (`ro`, `rw` or `bss`; no direct type, see
  "Direct page segments"), `align`, `start`, `optional`, `define`, and
  milestone 9's `run`, `offset`, `align_load` and `fillval`. `bank`
  isn't supported.
- As in ld65, section, attribute and keyword names are matched ignoring
  case; memory area and segment names are not. Commas between
  attributes are optional, `#` starts a comment, strings have no
  escapes, and booleans are `yes`/`no` (or `true`/`false`). A section may
  appear more than once, and a segment may name an area defined later
  (ld65 requires `MEMORY` first).
- Parsing stops at the first syntax error. Everything else (values out
  of range, missing or repeated attributes, unknown areas, names defined
  twice, ld65 features not supported) is reported and parsing goes on,
  so one run shows every such problem.

**Placement and output** (`link.c`). Segments are placed in the order
`SEGMENTS` lists them within each memory area; pieces of a segment from
several objects are concatenated in command-line order, each aligned to
its own alignment. Errors: a segment in an object but not in the config
(naming the object), a non-optional segment that is missing, a segment
that overflows its area, and a `start` outside its area, before the end
of the segments ahead of it, or not a multiple of its `align`. An
optional segment no object has is still placed (size 0), so its symbols
are defined. Gaps between segments are filled with the area's `fillval`
(default 0). Each area with a file is written from its start address to
the end of its last segment, or its whole `size` with `fill = yes`;
areas that share a file are written one after another in `MEMORY` order.
Nothing is written after an error.

**Uninitialized space and `bss`.** `ld69` gives uninitialized bytes the
area's `fillval` wherever the image includes them, as ld65 does. Unlike
ld65, an area's image ends at its last initialized byte (unless `fill =
yes`), so trailing `.res` space isn't written: a segment made only of
`.res`, last in its area, works as `bss` even without `type = bss`.
S-records and Intel HEX can leave out uninitialized bytes anywhere.
`type = bss` makes initialized bytes in the segment an error, naming the
object and segment (ld65 warns and drops them); it changes nothing in
the output.

**Fixups** are checked against the range of their kind, with the
assembler's messages, at the operand's position in the source. `DIRECT`
takes the low byte of any address; that the address is in DP's page is
for `.setdp` assertions and the direct-segment page rule.

**Symbols.** After placement, the linker defines the configuration's
symbols, then every object's exports, in command-line order. A segment
with `define = yes` gets `__NAME_LOAD__`, `__NAME_RUN__` and
`__NAME_SIZE__`, as in ld65. A name defined twice is an error at the
second definition, with a note at the first. Every import must name a
defined symbol ("'x' is imported, but nothing exports it", at the
`.import`). An export's value is computed when first needed, so it may
depend on imports in other modules; one that depends on itself is an
error at its definition, reported once. Every export is computed on
every link (see "Milestone 4 outputs").

### Command lines

- `ca69 [-o file.o] [--cpu CPU] [--feature NAME] [-I dir]... [-D
  name[=value]]... file.s`: the default output is the input name with
  its extension replaced by `.o`, as in ca65. `-I` has the long form
  `--include-dir`, as in ca65. Listing and debug options: see
  "Milestone 4 outputs".
- `ld69 -C config [-o file] file.o...`: `-o` names `%O` (default
  `a.out`, as in ld65). Map, label and debug files: see "Milestone 4
  outputs" and milestone 9.
- `od69 file.o...`.
- No built-in targets (ld65's `-t`).
- Command-line tests write into the build tree.

### Listings and debug information

- `ca69` produces an **assembler listing** (source, addresses, bytes,
  macro expansions on request; see "Milestone 4 outputs").
- ld65-style debug info (`--dbgfile`) came in milestone 9. The
  architecture was built for it from the start: every token,
  expression, fragment and symbol carries a source position, symbols are
  tracked with scopes, and the object format is extensible.

### Milestone 4 outputs

A `ca69` listing, `ld69` output formats in ld65's `FILES` section, a
map file, a label file, and `--bin-include-dir` (checked with ca65 2.19,
ld65 2.19 and lwlink 4.23). The milestone's acceptance was output
running in an emulator of the SB 6809 Mk2.

**`--bin-include-dir`.** As in ca65: `-I` directories are searched for
`.include` only, and `--bin-include-dir dir` (no short form) for
`.incbin` only. The directories of the files being read are searched
first for both.

**Listing** (`ca69 -l file`, `--listing`; `listing.c`). ca65's layout:

```
ca65 V2.19 - Git 16258d812
Main file   : a.s
Current file: a.s

000000r 1  A9 01        start:  lda #1
000002r 1  AD rr rr             lda ext
00000Dr 1                       .include "inc.inc"
00000Dr 2  07                   .byte INCVAL
00000Er 1  xx xx xx xx          .res 300
00C000  1  EA           abs1:   nop
```

- A header (`ca69 VERSION`, the main file's name and the current
  one's), then one line per source line read: address, `r` if it is
  relocatable (not in an `.org` region), the include depth, up to 4
  bytes, and the line's text as written (tabs kept).
- Addresses have 4 hex digits, not ca65's 6, and the depth's column is
  2 characters wider, so the text still starts in column 25 and tabs
  line up as in the source. No trailing blanks.
- Bytes the linker fills in are `rr`, uninitialized bytes `xx`. A
  statement with more than 4 bytes continues on lines with only an
  address and bytes, up to `--list-bytes n` bytes (default 12; 4 to
  255, or 0 for no limit), which `.listbytes n` (4 to 255 or
  `unlimited`, as in ca65, checked without `-l` too) changes from where
  it appears.
- Every line read is listed: lines in false conditionals, macro
  definitions, `.include` lines (followed by the included file's lines).
- `.list on|off|+|-` adjusts a counter, as in ca65: `-l` starts it at
  1, and lines are listed while it is above 0; below 0 is an error. The
  `.list` lines that turn listing off and on are listed. `.list` alone
  means `.list on`; without `-l` the argument is checked but the counter
  isn't.
- The listing is written only if assembly succeeds, as ca65's. Pages
  (`.pagelength`, `--pagelength`) came in milestone 6. Unlike ca65, no
  line is listed for the end of the file.

**Macro expansions in the listing.** Both ca65's style and lwasm's,
since listing every expansion can make a listing very large:

- By default, as ca65: the call line shows the expansion's bytes (up to
  the `--list-bytes` limit), and the expansion's lines aren't listed.
- With `--list-expansions` (ca69's own), as lwasm: the call line has no
  bytes, and the expansion's lines follow it with their addresses and
  bytes, the body's text as written in the `.macro`, and `+` after the
  depth for each level of expansion (`1+`, `1++`).
- `.list off` in a macro body hides the lines read after it. By
  default, as in ca65 2.19, the call line still shows all of the
  expansion's bytes, and the lines after the call are hidden until a
  `.list on`. With `--list-expansions`, the expansion's lines after it
  are hidden too.

**Output formats.** ld65's `FILES` section gives each output file a
format:

```
FILES {
    %O: format = ihex;
    "rom.bin": format = bin;
}
```

- Formats `bin` (or `binary`; the default), `srec`, `ihex`, and `flex`
  (milestone 12). ld65 has no hex formats, so `srec` and `ihex` are
  ld69's own names (lwlink's `-f` values).
- As in ld65, a file in `FILES` must be one that `MEMORY` names, and its
  format may be given once. Unlike ld65, `FILES` may come before
  `MEMORY`. No command-line format option, as in ld65.

**What an S-record or Intel HEX file holds.** Only initialized bytes,
at their load addresses: not the gaps between segments, uninitialized
space, `fill = yes` padding, or `bss` segments. A program loaded into
RAM through a monitor then changes only the memory it defines (lwlink
also leaves out `bss`). For an EEPROM programmer, the raw image is the
file to use; hex files get no address offset.

**Records.**

- At most 16 data bytes a record (as lwlink and lwasm), starting a new
  record where initialized bytes resume after a gap.
- S-records: `S1` data records and an `S9` end record with the entry
  point (0 without one). No `S0` header or `S5` count, as lwlink: a
  simple monitor's loader may handle only `S1` and `S9`.
- Intel HEX: type 00 data records, a type 05 start address record when
  there is an entry point, and the end record `:00000001FF`; no extended
  address records, which 16-bit addresses don't need. The Mk2 monitor's
  loader rejects every type but 00 and 01.
- Lines end with CR LF on every platform, as lwlink and lwasm write
  them: the Mk2 monitor ends a line only on CR. The listing, map and
  label files end lines with LF on every platform, so their tests
  compare the same bytes everywhere.

**Map file** (`ld69 -m file`, `--mapfile`; `-vm` for a verbose one;
`map.c`). ld65's layout:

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
...
Imports list:
-------------
ext (m.o):
    a.o                       a.s:1
```

- Each object's pieces of segments (offset, size, alignment, padding
  before it); every segment (start, end, size, alignment), in address
  order; exports by name (byte order) and by value (unsigned, then
  name), two to a line, with flags; and each import with the objects
  and positions that import it.
- Addresses and sizes with 4 hex digits rather than 6 (5 for a size of
  $10000), with the headings over them. A constant outside
  $0000-$FFFF is shown with all its digits, as ld65 does.
- Flags: `R` if something imports it, `L` for a label or `E` for a
  constant, and `A` absolute or `D` direct (ld65's `Z`).
- As in ld65, `-m` lists only exports that something imports, and
  segments and pieces that aren't empty; `-vm` lists all of them,
  including the linker's symbols (from `[linker generated]`); `-vm`
  without `-m` does nothing. Blank lines between the lists as ld65's,
  no trailing blanks. The map is written only when the link succeeds.

**Every export computed.** ld65 computes exports nothing uses only
when it writes a map or label file, so `bad = 5 / zero` fails the link
only with `-m` or `-Ln`. `ld69` computes every export on every link, so
asking for a map file can't change whether a link succeeds.

**Label file** (`ld69 -Ln file`). A generic format, easily converted
to any other: one symbol a line, `NAME=VALUE`, the value as `0x` and 4
uppercase hex digits (`start=0x8000`; all the digits for a constant
outside $0000-$FFFF).

- Every export (constants and the linker's symbols included), then
  every label from objects assembled with `-g`, in the order of the
  objects and of the names' first appearance in each source.
- Labels only, not unexported `=` constants (as ld65), and not unnamed
  labels; cheap locals as `@name` (a name may appear more than once, as
  in ld65's file); a macro's `.local` labels under ca69's generated
  names (`lp#1`); an exported label once (ld65 lists it twice).
- Written only when the link succeeds. `-Ln` keeps ld65's option name,
  though ld65's file is VICE's format; an option such as
  `--label-format` could choose other formats later.

**Labels in objects.** `ca69 -g` (`--debug-info`, as in ca65) writes
the object's symbols, which the label file needs (ld65 needs `ca65 -g`
too). Milestone 9 made this a symbols section with every symbol, plus
line information ("Debug information in objects as built").

**Loading in an emulator.** The milestone's "output loads" is shown in
**usim** (Ray Bellis, github.com/raybellis/usim; C++20, MPL-2.0), a
library of emulated chips that a short C++ program wires into a machine:
a 6809, and an MC6850 ACIA that interrupts on receive when its control
register enables it, as the Mk2's ROM does. `tools/mk2emu/` is the Mk2
machine for usim (ROM from $8000, the ACIA at $80F0 on FIRQ), built
against a usim checkout beside this one, and `check.py`, which runs it.
XRoar emulates only Dragons and CoCos, gorsat/6809's ACIA never
interrupts, and MAME would need a Mk2 driver, so usim was chosen.

- `tests/link/mk2/hello.s`, a small program for the Mk2's RAM at $1000,
  prints a message through the ROM's `cputs` and returns; it is linked
  as Intel HEX and compared with an expected file (`ld69_link_mk2_hello`).
- `check.py` assembles and links the ROM and the program with a build
  tree's tools, starts the emulator with the ROM as `ld69` wrote it in
  Intel HEX, types the monitor's `H` command and the program's records,
  then `K` (call, so the monitor's prompt coming back shows the program
  returned), and checks the records were taken, the message printed and
  the prompt back. With `-i` the machine types a file's bytes into the
  ACIA from the monitor's first prompt, and halts a set number of cycles
  after the input is used up. usim gives each access to the first device
  attached at the address, so the ACIA is attached before the ROM.
- The monitor's `H` command had never been used (the monitor was
  ported from a 6502 version) and couldn't read standard records; both
  bugs were fixed in the port and in the original sources, without
  changing any size (`tests/link/mk2/README.md`, "Fixes to the
  original").
- The Mk2 ROM is also linked as S-records and Intel HEX and compared
  with expected files, each checked against `mk2.bin` with `srec_cat`
  before it was committed.

### Milestones 5, 6, 8 and 9

Milestone 4's "later" work was too big for one milestone, so it was
split by kind (checked with ca65 2.19, ld65 2.19, ar65 2.19 and SRecord
1.65): the assembler's language first, since most ca65 programs lean
on it (5: scopes and data structures; 6: text and tokens), then
libraries (8), then the linker's rarer features and debug information
(9). `tr69` was put ahead of the last two as milestone 7.

**ca65's directives.** Against ca65 2.19's 167 directive and function
names, everything is implemented except:

- the 6502-only `.a16`/`.a8`, `.i16`/`.i8`, `.asize`, `.isize`,
  `.smart`, the `.p02`-style CPU selectors and their `.ifp02`-style
  conditionals, `.bank`, `.bankbytes`, `.faraddr`, `.forceword`,
  `.macpack` (its packages are 6502 macros), and the `zp` spellings
  (6809 names only, "Direct page segments"). ca65's `.cpu` (one bit per
  6502 instruction set) means nothing here; `.ismnemonic` covers the
  usual need, and `.pushcpu`/`.popcpu` save and restore `.setcpu`'s CPU;
- `.fileopt` (comments in the object, which nothing reads),
  `.autoimport` (error-prone), and `.condes`, `.constructor`,
  `.destructor` and `.interruptor` with ld65's `CONDES` feature (tables
  cc65's C runtime uses), unless a use appears;
- of ca65's `.feature`s, the 6502-only `bracket_as_indirect` and
  `long_jsr_jmp_rts`, and those that change statements rather than
  text: `labels_without_colons`, `dollar_is_pc`, `pc_assignment`,
  `ubiquitous_idents` and `force_range`. They mostly serve sources
  written for other assemblers, which `tr69` is for. `addrsize` is
  accepted and ignored, as in ca65 2.19.

**Tests compared with ca65.** ca65 assembles only 6502 code, but data
directives, symbols, structures, `.repeat`, `.define`, string functions
and `.charmap` don't depend on the CPU: a source that uses only those
assembles to the same bytes with ca65 and ca69. So milestones 5 and 6
were done when each feature gave the symbol values and bytes ca65 2.19
gives, shown by comparison tests, plus unit tests for the 6809 sides.
The sources are in `tests/ca65/`, each image made by ca65 and ld65
committed beside it by `tools/ca65ref.py` and checked by ctest without
cc65. The sources write wider values with `.dbyt` (ca65's `.word`,
`.addr` and `.dword` are little-endian), and avoid `<`, `>` and `^` as
byte operators and negative `.byte` and `.dbyt` values;
`tests/ca65/README.md` has the rules. Anything ca65 or ld65 prints
fails `tools/ca65ref.py`, so the images come from clean builds.

**Scopes, structures and the rest of milestone 5,** as ca65 2.19 does
them, except where marked:

- `.proc pr` defines the label `pr` and opens the scope `pr` (scopes and
  symbols are named apart). It starts a new scope for cheap locals.
  Names not defined in the proc are found in the scopes around it, and
  `pr::inner` reaches into it from outside. `.scope` may be anonymous; a
  scope can't be opened twice; a cheap-local scope starts at `.proc` and
  at the end of any scope, not at `.scope`. `a::b` names a scope found
  from the current one outwards, then the scopes inside it, and must
  come after the scope is opened; `::b` is the file's; names can be
  defined in another scope (`sc::late = 1`). Unnamed labels don't
  depend on scopes.
- `.export` and `.global` name the current scope's symbol, and an export
  of a name the scope doesn't define exports the one around it. Objects
  name exports and imports without their scopes, so two scopes
  exporting the same name is an error at assembly (ca65 writes both,
  and ld65 reports a duplicate), as is importing a name another scope
  exports; the same name imported in two scopes is one import.
- Names in messages, in `-g` symbols and in the label file have their
  scopes (`pr::inner`, `pr::@c`; anonymous scopes left out).

**Scopes as built (milestone 5, task 2).** Two deliberate differences
from ca65 (checked with its source, `symtab.c`, `symbol.c`, `expr.c`):

- **Finding a name in the scopes around.** ca65 binds every name used
  in a scope to that scope, and only at the end of assembly looks in the
  scopes around for one still undefined. So in ca65, with `outer = 2` at
  file scope, `.if outer = 2` inside a `.proc` is "Constant expression
  expected". ca69 looks outwards at once: a name already defined (or
  imported) in a scope around is that symbol straight away, so `.if
  outer` works. To keep ca69 from giving other bytes than ca65 where
  they differ, the name is kept as an alias in each scope from the
  current one out to that one, and defining it in one of them afterwards
  is an error ("'shadow' can't be defined in this scope after a use of
  '::shadow' from a scope around it"). A name not defined anywhere yet
  is resolved at the end, as in ca65. Consequences that stay different:
  in ca65, using `outer` in a proc makes a later `.defined(outer)` there
  0 and leaves `::outer` unreferenced; in ca69 both are 1. And `v .set`
  in a scope after a use there of a `v` from around it is an error;
  ca65 makes a new `pr::v`.
- **`.sizeof` of a scope.** ca65 evaluates it on the spot, so it is an
  error before the scope is closed. In ca69 it is a value that layout
  fills in (relaxed sizes are known only then anyway): allowed inside
  the scope and after it, 0 for an empty scope. The scope must have been
  opened. The size is the bytes put into the segment that was current
  when the scope was opened, from its start to its end, as ca65's.

**Structures as built (milestone 5, task 3).** As ca65 (`structs.c`;
`tests/ca65/structs.s`), except where marked:

- A named `.struct`, `.union` or `.enum` opens a scope for its members;
  an anonymous one defines them in the current scope. A structure
  member is `[name] storage [count]`: `.byte`/`.byt` 1,
  `.dbyt`/`.word`/`.addr` 2, `.dword` 4, `.res n`, `.tag name`, or a
  nested `.struct`/`.union`; the count must be at least 1, and a member
  at most $FFFFFF bytes. A member is a constant (its offset) with a
  size. An anonymous nested structure continues the offsets around it;
  a named one starts at 0, though its size counts in the one around it.
  `.org n` sets the next member's offset without changing the size.
  Members are constants, so they aren't labels.
- Enum members are `name [= value]`: the value given (any expression),
  or 1 more than the member before. An enum has no size.
- Conditionals and macro calls work inside (a false `.if` skips
  members); any other directive is an error. A wrong end (`.endunion`
  for a `.struct`) is an error but ends it anyway. Defining a member
  starts a cheap-local scope, as does the end of a named structure.
- `.tag name[, count]` outside a structure reserves its size,
  uninitialized (at most 65536 bytes, as `.res`).
- `.sizeof(name)`: a scope of that name if there is one, otherwise a
  symbol. Each label has a size: the bytes its line puts into its
  segment (a hidden constant, `Symbol.size_sym`, which layout fills in
  when the line has a relaxed fragment). A `.proc`'s label has the
  proc's size. `.sizeof` of a label on its own line, or not defined yet,
  is an error, as in ca65; sizes are 0 for a line that switches
  segments or calls a macro.
- **Different from ca65:** a label on a line that switches regions
  (`.org`, `.reloc`) has size 0 (ca65 subtracts addresses across the
  regions); and a size that layout works out can be used before layout.

**Symbols and shortcuts as built (milestone 5, task 4).** As ca65
(`tests/ca65/variables.s`, `segstack.s`):

- **`.set`**: `name .set value`, for a plain name, a cheap local or a
  name with scopes; the value a constant known on its line. Each use has
  the variable's value at that point; a use before the first `.set` has
  the first value. Each `.set` after the first makes a new symbol of
  that name (`symtab_define_var`), so expressions keep the symbol they
  were given. A variable can't be defined with `=` or as a label, nor
  exported or declared global. Each `.set` starts a cheap-local scope.
- **References**, as ca65's `SF_REFERENCED`: a symbol is referenced
  once an assembled line uses it in an expression (`.assert` included),
  names it in `.referto`/`.refto`, or exports it (`.export`, not
  `.global` or `.import`); `.defined`, `.ifdef`, `.sizeof` and the tests
  themselves don't count. `.referenced(name)` (`.ref`), `.ifref` and
  `.ifnref` look the name up as `.defined` does. `.referto` of a name
  never defined is an error at the end.
- **Segments**: `.code`, `.rodata`, `.data` and `.bss` are `.segment`
  with that name and no address size. `.pushseg`/`.popseg` save and
  restore the segment, at most 16 deep (the segment comes back in the
  `.org` region it was in); `.pushcpu`/`.popcpu` the CPU, at most 8
  deep. Popping an empty stack and pushing a full one are errors; a
  stack not empty at the end gets a warning, at the latest push (ca65's
  has no position).

**Text and tokens (milestone 6).** As ca65 2.19 (checked with its
manual and source), except where marked.

- **Where each works.** ca65 handles these at three levels, and ca69
  does the same:
  - `.define` names are replaced as tokens are read, so everywhere,
    including skipped lines and bodies being stored by `.macro`,
    `.define` and `.repeat` (a body stores a define's tokens as they are
    then). Only the name after `.define` and `.undefine` isn't replaced.
    In ca69 this is `define.c`, a layer between the input stack and the
    token reader; a replacement is popped when it runs out, and
    conditionals count input depth without replacements, so a `.define`
    can stand for `.if`. Errors in a replacement's tokens are at the
    `.define`'s line, as in ca65.
  - The token functions `.concat`, `.left`, `.mid`, `.right`,
    `.string`, `.ident` and `.sprintf` run when the parser reaches them
    (ca65's `NextTok`), not while a body is stored or a line is skipped.
    In ca69 they are a filter on the token reader (`tokfunc.c`), called
    as each token becomes current; results go back into the input as a
    short expansion (`INPUT_RESULT`). An `.elseif` whose condition is to
    be read makes its branch active first, so they run in it.
  - The rest are expression functions (`.strat`, `.tcount`, `.match`,
    `.xmatch`, `.ismnemonic`, `.definedmacro`, `.addrsize`, `.time`,
    `.version`) or directives.
- **`.repeat count[, name]` ... `.endrepeat` (`.endrep`).** The count is
  a constant known on its line, at least 0. The body is stored like a
  macro's and replayed `count` times (`INPUT_REPEAT`), each identifier
  `name` replaced by the pass number from 0 (`.strlen("i")` stays as it
  is). Nested repeats work; an inner counter or label named like an
  outer counter is an error. Conditionals must end in the pass they
  start in; errors in a pass get a note naming the pass. A repeat's
  bytes are listed on the `.repeat` line, its lines with the address
  before its passes (ca65: after).
- **`.exitmacro` in a `.repeat` (decided).** Inside a macro, it ends the
  macro's expansion and the repeats inside it at once, as the manual
  says. ca65 2.19 runs the remaining repeats to the end, skipping only
  the macro's lines after them (`m 3` gives 50 51 52 in ca65, 50 in
  ca69). Outside a macro it is an error, even in a `.repeat`.
- **`.define name[(params)] tokens`.** The body is the rest of the line;
  a `(` straight after the name always starts the parameter list. A call
  takes its arguments **without** parentheses, separated by commas, the
  last one to the end of the line; `{}` wraps one. There must be as
  many arguments as parameters. So with `.define TWICE(v) (v*2)`,
  `TWICE(3)+1` is 5. A define that uses its own name is an error. Names
  are case-sensitive and share the namespace with `.macro`. `.undefine`
  (`.undef`) removes one. The token after a define's name is read with
  replacement on, as in ca65.
- **A define's arguments (decided: a known difference).** ca65 runs the
  token functions while it reads a `.define`'s arguments, so `SUM
  .concat("a", "b"), 3` passes `"ab"` and 3. ca69 reads them below the
  layer where the functions run, so the argument ends at the comma
  inside `.concat`'s parentheses (an error). In braces it works as in
  ca65; one-parameter defines and arguments without commas give the
  same results.
- **`.definedmacro(name)` and `.delmacro`** are for `.macro` names.
  Deleting a macro during its own expansion is an error.
- **Token functions.** `.concat` joins strings. `.left`, `.right` and
  `.mid` take tokens, optionally in `{}`; negative counts are 0, and a
  `.mid` start outside 0 to 100 is silently 0. `(` and `)` don't nest
  in their lists (`.left(1, (2))` takes `( 2`). `.string(x)` turns a
  name (with its scopes as written), a cheap local or a constant
  expression into a string; `.ident("lab")` turns a string into a name.
  After an error the rest of the line is skipped without running the
  functions in it, so a line gets one message.
- **`.sprintf`'s formatting (decided): C's rules, on 32-bit values.**
  `%%`, the flags `-+ #0`, width and precision, and `d i o u x X s c`.
  ca65 2.19's own printf pads `%5s` and `%3c` on the wrong side, takes
  `%x` as signed, and gives `%X`, `%u` and `%o` of a negative value as
  64 bits; ca69 does as C's printf does with 32-bit values.
- **Expression functions.** `.strat("hello", 1)` is `'e'`, through the
  character map. `.tcount(tokens)` counts tokens (braces around them
  not counted). `.match(a, b)` compares kinds of token, `.xmatch` also
  values; each directive and function is its own kind, ca65's aliases
  the same, an operator's spellings the same token. `.ismnemonic(name)`
  (`.ismnem`) is 1 for an instruction of the current CPU.
- **Character maps.** `.charmap index, code` (both 0 to 255; identity
  at first). Through the map: strings in `.byte` and `.asciiz`,
  `.strat`'s result, and every character constant in an expression,
  `.charmap`'s own index included. Not through it: strings in
  `.literal`, `.out`, `.error` and the token functions.
  `.pushcharmap`/`.popcharmap`, at most 16 deep.
- **How text is read.** A `ScanOptions` (`scanner.h`) in
  `AsmOptions.scan`, which every file's scanner points to; a change
  applies from the next token scanned. `.feature`, `.case` and
  `.linecont` take `+`, `-`, `on`, `off`, or nothing for on.
  - `.linecont` is `.feature line_continuations`: a backslash at the
    end of a line joins the next to it.
  - `.localchar '@'|'?'` sets the character that starts cheap locals.
  - `.case -` (and `-i`, `--ignore-case`) makes names case-insensitive
    by upper-casing them as they are scanned, so they are upper-case in
    objects, maps and label files too, as in ca65. `-D` names aren't
    upper-cased (as in ca65).
  - The text features (`--feature` sets each from the start):
    `string_escapes`, `c_comments`, `underline_in_numbers`,
    `loose_string_term`, `loose_char_term`, `missing_char_term`,
    `at_in_identifiers`, `dollar_in_identifiers`,
    `leading_dot_in_identifiers`.
  - `leading_dot_in_identifiers` needs the keywords while scanning, as
    ca65's scanner does: `scanner.c` has ca65 2.19's list plus ca69's
    own (`.setdp`, `.exportdp`, `.importdp`, `.globaldp`). **A new
    ca69-only directive or function must be added to that list**
    (ctest's `manual_ca69_keywords` and `vscode_grammar_words` check
    it).
  - A C comment or a continuation may take lines with no token; a
    statement's lines are listed with its address (ca65 lists the later
    ones with the address after it).
- **Small directives.**
  - `.fatal "message"` is an error, and assembly stops with nothing more
    checked (ca69's message has a position; ca65's hasn't).
  - `.end` ends the input: nothing after it is read, not even the rest
    of the files that included this one; open files and expansions are
    closed with the usual checks. The rest of its line is ignored
    (`.end start`). In a macro expansion ca65 2.19 fails an internal
    check; ca69 ends there as anywhere else.
  - `.time` is the time of assembly, read each time it is used.
  - `.version` (decided) is ca69's own version, by ca65's formula of
    major × $100 + minor ($0101 for 1.1); ca65 2.19 gives $0213.
  - `.addrsize(name)` is 1 for a direct symbol, 2 for an absolute one,
    0 if not known (with a warning for one only referenced so far); a
    name never seen is an error, as in ca65.
  - `.debuginfo +|-` is `-g`; the last one in the source decides.
  - `.pagelength n|unlimited` (and `--pagelength n`), n from 32 to 127
    (or -1 for none): a form feed and the listing's header again every
    n lines, as ca65; the last one decides.

**Scoped names outside the assembler.** In the map, exports are by name
only (an export's name is global, as in ca65). In the label file, ld65
writes scoped labels by their plain names, so `pr::inner` and
`sc::inner` both appear as `inner`; ca69's generic label file writes the
qualified name instead (`pr::inner=0x8005`), which can't be mistaken
for another. The `vice` format writes plain names, as ld65's.

**MS BASIC and legacy sources.** The Mk2 ROM's `msbasic.s` (5,400
lines; `tests/link/mk2` uses a 16-byte stand-in) is not ca69 syntax.
Translating such sources is milestone 7 (`tr69`).

### Translating legacy sources (milestone 7)

**Goal.** Take a source written for a legacy 6809 assembler and produce
ca69 source that assembles and links to the same bytes at the same
addresses as the legacy assembler made. Faithful bytes come first;
readable output second. A dialect is always named: the same line can
mean different bytes in each. The dialects are `as9` (this milestone),
`a09` (milestone 11) and `asmb` (milestone 12).

**Tools.**

- `tr69 --dialect NAME [-o out.s] [--ld-config out.cfg] file...` writes
  the translated source (by default the first file's name with `.s`; it
  won't write over an input), and the linker configuration only when
  `--ld-config` names a file. After an error it writes nothing.
- `ca69 --dialect NAME` translates the source as it is read and
  assembles the result, writing only the object (and with `--ld-config
  FILE`, the configuration, written only when the object is).
  `--dialect-feature` works as in `tr69`.
- Both use one translation library, `src/tr69/` (`tr69lib`), which
  `ca69` links. It produces the text and, for each output line, the
  source file and line it came from (one source line can become several
  output lines). The scanner holds this line map, so every position,
  and so every diagnostic, is the original's file and line (columns are
  the translated text's, except in the translator's own messages); the
  listing shows the translated lines, its page headers naming the
  original file. tr69's own first lines are reported as the file with
  no line.
- `tr69 --dump-lines` prints each line of the translation after its
  source's `FILE:LINE` and a tab (`-` for tr69's own lines).

**as9, as checked.** The Motorola 6809 freeware assembler, for which
`reference/ExBasROM.asm` (the Extended BASIC that the Mk2's `msbasic.s`
was hand-ported from) was written. Checked with as9 itself and its
source (`as.c`, `do9.c`, `eval.c`, `pseudo.c`, `util.c`); its nearest
manual, `as11v2.pdf`, documents a later version (`INCLUDE`,
`IFD`/`IFND`, `=`, `CODE`/`DATA`/`BSS` aren't in this as9).

- Lines: empty, or `*` or `;` in column 1, is a comment. A label starts
  in column 1 and runs to whitespace, with an optional `:`. Each
  instruction or directive reads only what it needs from the operand:
  whatever is left is comment. So `ASLB  X2 & BET RID OF BIT 7` is all
  comment, and a translator needs the opcode table to find comments.
- Names start with a letter, `_` or `.`, and go on with those, digits
  and `$`; they are case-sensitive, mnemonics and register names
  aren't. A name may be a mnemonic (`ExBasROM.asm` has `SWI`, `SWI2`,
  `SWI3`).
- Expressions are evaluated strictly left to right with `+ - * / % & |
  ^`: no precedence, and no parentheses (`2+3*4` is 20). A term is a
  number (`$` hex, `%` binary, `@` octal, decimal), `*` (the statement's
  address, also in every item of an `FDB` list), `'c` (no closing
  quote), or a symbol, with an optional leading `-`. Anything else is a
  term worth 0 that ends the expression, the rest of the line being
  comment: `(2+3)*4` is 0, `$'$'` is 0, `FCB $80+'R',3` is one byte.
  None of these is reported.
- `<` forces direct (keeping the low byte), `>` extended. A symbol not
  yet defined when first read gives the largest form (extended, 16-bit
  offset, 16-bit PC-relative); a defined value below $100 is direct; the
  direct page is always 0. Indexed: forced `>` is 16-bit and `<` 8-bit,
  even for 0; else 0 is `,R`, -16 to 15 5-bit (not indirect), -128 to
  127 8-bit; `,PCR` likewise from the distance.
- How an operand is read: `#` first is immediate; a `,` anywhere before
  the first blank, indexed; `[` first, indirect; else direct or
  extended. Register names are matched only when followed by a blank,
  the end, or one of `,+-];*`. Register lists and pairs end at the first
  character that isn't part of them.
- Values that don't fit are cut down, silently except that `FCB` warns
  above $FF; ca69 reports all of these as errors.
- Mnemonics are the 6809's (no 6309), plus `cpx` (`cmpx`) and `sys n`
  (`swi` followed by the low byte of `n`).
- Directives: `ORG`, `EQU` (label required), `FCB`, `FDB`, `FCC` (the
  first character is the delimiter), `RMB`, `ZMB`/`BSZ` (zeros), `FILL
  value,count`, `END` (ignored: lines after it are assembled), and
  listing controls `OPT`, `PAG`/`PAGE`, `NAM`/`NAME`, `SPC`, `TTL`. A
  label gets the address before its statement, on any directive but
  `EQU`. Several files on the command line are assembled as one source.
- Output: `s19` writes S-records at their addresses; `bin` writes all
  bytes end to end, so reference images come from the S-records.
- as9 crashes on a source that turns its listing on with `OPT l` and off
  with `OPT nol` when run without a listing, so `tests/as9` doesn't use
  them.

**How `msbasic.s` differs from `ExBasROM.asm`.** Besides the Mk2 port:
18 expressions parenthesized for lwasm's precedence (`TOK_USR EQU
*-FUNC_TAB/2+$7F` is `$83` in as9), `#'"` given a closing quote, and
`CMPA $'$'` made `CMPA #'$'`, a typo in the original that as9
assembles as `CMPA $00`.

**Translation.**

- Rewrite only what ca69 reads differently; keep the original's names,
  case, layout and comments otherwise. Labels get a colon; `*` comment
  lines and trailing comments get `;`, placed so the comment's text
  keeps its column where there is room; directives become ca69's, in
  the case of the line's mnemonic (`FCB` → `.BYTE`, `fcb` → `.byte`).
  Trailing blanks are dropped.
- The output starts with `; Translated by tr69 from NAME (as9
  dialect).`, `.setcpu "6809"`, and the `.feature`s it needs
  (`dollar_in_identifiers`, `leading_dot_in_identifiers`).
- A label or `EQU` named like a mnemonic (of any CPU) is defined as
  `::SWI3:` or `::SWI3 = ...`; uses are left as they are (ca65 does the
  same; its `ubiquitous_idents` covers only macros). A `.` other than
  first in a name becomes `_`, everywhere, with a note at the
  definition.
- Expressions are parsed by the dialect's rules and written as ca65
  expressions with the same value, with parentheses where ca65 would
  group them differently. Constants ca69 doesn't read (`@17`) become
  hex; decimal loses leading zeros; a constant that wraps past 32 bits
  is written wrapped, in hex. `%` becomes `.mod`. Characters: `'c`
  becomes `'c'`, or hex for `'`, `\`, control characters and DEL; a
  byte above $7F is negative, as as9 reads a signed `char`.
- **Accidents.** Where as9 does something accidental (a term worth 0,
  text after an expression dropped as comment where a list or more
  expression could follow), the translation gives as9's bytes and a
  warning. Refined on `ExBasROM.asm`: a closing quote at the end of an
  operand is harmless and not reported, but before more of a list it
  is; `$-01` (0-01, the value meant) isn't reported, `$-10` is; a term
  worth 0 before `+` isn't. What's left in `ExBasROM.asm` is the
  `CMPA $'$'` typo.
- **Errors.** What as9 reports as an error, `tr69` reports too, writing
  nothing for that line (an image as9 made with errors is no
  reference): an undefined symbol, a name defined twice, a bad label,
  `EQU` without a label, `FCC` or `FILL` incomplete, an unknown `OPT`
  or mnemonic (6309 ones included), division by zero (as9 crashes), and
  `do9.c`'s operand errors (offsets with auto-increment, steps other
  than 1 or 2, `[,R+]`, PC with them, a bad index register, `tfr`/`exg`
  sizes or PCR, a stack's own pointer). tr69's own: a label no
  expression can use (`X+1`), an `ORG` to an address it can't work out
  or outside $0000-$FFFF, and a symbol defined later in `ORG`, `EQU`,
  `RMB`, `ZMB` or `FILL`'s count (as9 then reports a phasing error or
  misplaces code).
- **Leniencies kept:** `#` before a `lea` operand, a read-modify-write
  or `jmp` operand, or a branch target; `0,X+` is `,X+`; `,PC` and
  `,PCR` get their offset of 0 written (`,PCR` with a warning: it is the
  address 0); `<,X` is `<0,X`.
- **Values.** Where the translator can't show that a value fits (it
  knows numbers, characters, and `EQU`s of those), it writes
  `.lobyte(...)` for an 8-bit place (`FCB`, `FILL`'s value, an 8-bit
  immediate, `sys`'s byte); a value known out of range is cut down the
  same way, with a warning. 16-bit places are left as they are:
  addresses fit, and a value that doesn't is an error in ca69, to fix by
  hand.
- **`<` and `>`** are kept where ca69 reads them as as9 does (direct or
  extended, indexed); `<` on an 8-bit value becomes `.lobyte()`;
  elsewhere both change nothing in as9 and are dropped.
- **Forward references**, as as9 sees them (definitions tracked in
  source order), get `>` where as9 chooses a size (direct or extended
  operands, indexed offsets, `,PC`/`,PCR`, indirect), so ca69 gives the
  largest form too. A `<` given wins.
- Directives: `FCB` is `.byte`, `FDB` `.word`, `FCC` `.byte "..."`
  (runs of printable characters as strings, the rest as numbers), `RMB`
  `.res n`, `ZMB`/`BSZ` `.res n, 0`, `FILL v,n` `.res n, v`, `EQU`
  `name = value`, `OPT l`/`nol` `.list on`/`off`; `END` and the other
  listing controls become comments (not `.end`). `cpx` becomes `cmpx`,
  `sys n` `swi` and `.byte n`. `*` in item k of a data list becomes
  `*-k*size`.
- **Parentheses** (the user's decision): by default the `as9` dialect
  reads them as as9 does, `(` being a term worth 0, with a warning.
  `--dialect-feature parentheses` (in `tr69` and `ca69`) enables them as
  an extension: one term, still read left to right inside (`(2+3*4)` is
  20), for sources like `msbasic.s` that were given parentheses for
  another assembler.
- **`ORG` blocks.** Each `ORG` starts a segment of its own, named from
  its address (`ORG_DB00`, `_2` for a second `ORG` to it), that begins
  with `.org`, so labels are constants and sizes are chosen as as9 chose
  them. A label on the `ORG` line stays at the end of the block before.
  Code before the first `ORG` is in a block at 0. Blocks may mix
  reserved space and bytes, and blocks only reserving space may overlap
  others.

**The linker configuration** (`--ld-config FILE`). One memory area per
block, named after its segment, from its address to $FFFF (as9 doesn't
check overlaps either), with one segment in it. A block with bytes goes
to the output file; one of reserved space only is `type = bss` with
`file = ""`. The output is S-records, which keep each block at its
address as as9's `s19` does. The user can edit it or write their own.

**`ca69 --dialect`** translates only the file named on the command
line; as9 files assembled as one need `tr69`, which takes several.

**Tests and acceptance.**

- Unit tests of the library comparing the translated text, and
  command-line tests of `tr69` and `ca69 --dialect`.
- `tests/as9/`, as `tests/ca65/`: as9 sources of our own with as9's
  S-records, written by `tools/as9ref.py`. `as9_NAME` translates with
  `tr69`, assembles, links to S-records and compares the two as memory
  (`tests/support/image_compare`); `as9_dialect_NAME` does the same
  through `ca69 --dialect`.
- `tools/tr69check.py`, outside ctest since neither source is in the
  repository (both are Microsoft's): `exbasrom` (as9's bytes for
  `reference/ExBasROM.asm`, through `tr69` and `ca69 --dialect`),
  `comments` (where comments start, against as9's `w` option, which
  prints what it takes as comment; lines matched through `--dump-lines`;
  the known exceptions are as9's report after `A,X`, `B,X` and `D,X`,
  and the closing quotes tr69 takes into the operand), `msbasic`
  (`../mk2/rom/msbasic.s` with parentheses, against `msbasic.bin`) and
  `mk2` (the Mk2 ROM with that BASIC, run in `tools/mk2emu`, which types
  a short program and checks the answers; mk2emu's `-q cycles` types
  each line once the machine has been quiet that long, since BASIC's
  cold start clears the input buffer).

### Libraries (milestone 8)

`ar69` and libraries in `ld69`, as ar65 and ld65 2.19 do them (checked
by probes and their source: `src/ar65/`, `src/ld65/library.c`, `main.c`,
`filepath.c`), with a library format of ca69's own, specified in
`docs/LIBRARY.md`: the objects whole plus an index of each member's
exports.

**ar69.** `ar69 [v...] OP lib [file...]`, `OP` one of `r` (`a`: add or
replace), `d` (delete), `t` (`l`: list), `x` (extract); `-h`/`--help`
and `-V`/`--version` as in the other programs (ar65's `V` is an
operation). The operation ends the command line: everything after the
library is a file. Messages are ar65's, in ca69's form.

- A member is named by the file name after its last `/` or `\`, on
  every platform; names are compared exactly. `r` with a name already
  there replaces that member in its place; otherwise the member goes at
  the end. The same name twice in one command leaves the last. `r`
  creates the library if there is none; `d`, `t` and `x` need one. `d`
  takes members' names as written; `r` and `x` take file names.
- `r` checks each file by decoding it as an object (so a damaged object
  is refused, not only a wrong magic) and takes its exports for the
  index from it. Every write warns once for each pair of members that
  export the same name ("export 'putc' of member 'putc.o' in library
  'dup.lib' is duplicated in member 'alt.o'"); both stay.
- `t` prints the members' names in order; with `v`, after their sizes.
  `v v` with `r` or `d` prints each member's exports as the library is
  written. `v` as a separate argument counts before the operation only;
  as the operation's second letter (`tv`, `rv`) it counts for every
  operation, where ar65 counts it only for `t`. Other letters after the
  first are ignored, as in ar65.
- `x` writes the member's bytes exactly as `r` read them, to the file as
  named, stopping at the first member it can't find or file it can't
  write. `d` of a member that isn't there is a warning.
- The new library is built in memory and written once every operation
  has worked, so an error leaves the old file.
- **No modification times** (the user's decision): ar65 records each
  file's, warns when replacing a member by an older file, and gives an
  extracted file the member's time. Standard C can't read or set them
  (`src/` uses no POSIX APIs), and without them a library depends only
  on its members' bytes and order: the same inputs always make the same
  file.
- `od69` reads libraries too (by their magic): a line per member
  (`member puts.o: 254 bytes, exports puts`), then each member after a
  line naming it (`x.lib(puts.o):`), as an object is printed.

**ld69.**

- An input is a library or an object by its magic. Names ending `.lib`
  or `.a` (any case), or given with `--lib`, are looked for in the
  current directory, then each `-L`/`--lib-path` directory, then the
  one directory in `LD69_LIB`; `.o` or `.obj`, or `--obj`, likewise with
  `--obj-path` and `LD69_OBJ`. Other names are used as given. A
  directory is joined with `/` on every platform, as ld65 does. Not
  `CC65_HOME`'s equivalent or a compiled-in directory: ld69 installs no
  libraries. Options take their values as the next argument (ld65 also
  takes `-Ldir`).
- Files are taken in command-line order, and a library is searched where
  it appears: a member is linked if it exports a name that something
  linked imports and nothing has exported yet. The search goes through
  the members in library order, again and again, until a pass adds
  nothing, so a member can pull in another before or after it. A later
  object's imports are never looked for in an earlier library. A member
  is decoded when chosen (so a damaged member is an error only if it is
  needed), and its imports count from then on, in the same pass.
- The members linked are added, in library order, where the library is
  on the command line. A library none of whose members is needed is
  dropped without a message. Members are named `lib(member)`
  (`mk2.lib(monitor.o)`) in the map and in messages.
- The configuration's symbols are made after the search, so they don't
  count as exported in it, as in ld65.
- `-u sym` / `--force-import sym[:size]` (`absolute`/`abs` or
  `direct`) imports `sym` as if an object did, taken before any file as
  in ld65. Unresolved: "'x' is imported with -u, but nothing exports
  it". It marks its symbol as referenced, but the map's imports list
  doesn't show it.
- Library groups (ld65's `-(` ... `-)`) are left out unless needed;
  since the search already loops over a library, a group would loop
  over several (about 40 lines).
- An error in one input doesn't stop the others being read, so each is
  reported; nothing is linked.

**ca69.** `.forceimport name[: size], ...`, as `.import`, the import
written to the object whether or not anything refers to it (after those
used). As in ca65, a name can't be imported with both `.import` and
`.forceimport`; forcing a name twice is allowed, with the same size.

**Tests.**

- Unit tests of the library format (round trips, and each rejection
  `docs/LIBRARY.md` lists); command-line tests of `ar69` (output, and
  the library through `od69`; `x` compared byte for byte).
- `tests/link/lib/` (its README): member selection and order, `-L`,
  `--lib`, `-u`, and the map's names, with expected images from lwasm at
  fixed addresses. cmake takes `-L` as its own option, as it does `-C`,
  so the test of `-L` runs `ld69` directly.
- Tests of several modules compared with ld65 in `tests/ca65/` (its
  README): a directory of modules with a `link` file of lines `library
  LIB MODULE...` and one `link ARG...`; `tools/ca65ref.py` makes the
  libraries with ar65 and ctest with ar69. `modules`, `libsearch` and
  `liborder` check selection and order against ld65's.
- Acceptance: `ld69_link_mk2_lib` makes `mk2.lib` from the Mk2 ROM's
  modules other than `vectors.s` and links `vectors.o mk2.lib` to
  `mk2.bin`, the same image as from the objects; its map
  (`mk2-lib.map`) is committed, since `vectors.o` comes first in its
  modules list too.

### Linker features and debug information (milestone 9)

ld65's rarer features and cc65's debug file, as ld65 and ca65 2.19 do
them (checked by probes and their source: `src/ld65/config.c`,
`cfgexpr.c`, `main.c`, `mapfile.c`, `exports.c`, `dbgsyms.c`,
`dbgfile.c`, `bin.c`, `segments.c`, and cc65's reader
`src/dbginfo/dbginfo.c`), except where marked.

**Expressions and symbols in the configuration** (`config.c`).

- Expressions as ld65's: `+ - * /`, unary `+` and `-`, parentheses,
  numbers and symbol names. A negative value is taken as its 32 bits, so
  it is too large; division by zero is an error at the `/`.
- **When values are computed (wider than ld65).** A value without names
  is computed as the file is read. One that names a symbol is computed
  by the linker before it places the segments, so any attribute may
  name a symbol whose value doesn't depend on placement: `-D`'s, a
  `SYMBOLS` export or weak symbol, or an object's constant export, which
  overrides a weak one (cc65's `__STACKSIZE__`: `size = $C000 -
  __STACKSIZE__ - %S`). ld65 allows names only in a memory area's
  `start` and `size`. Naming a label, or a symbol the linker makes for a
  segment or area, is "the size of memory area 'ROM' can't depend on
  's', which isn't known until the segments are placed".
- **`SYMBOLS`**: `name: type = export, value = expr;` defines a symbol;
  `type = weak` defines one unless `-D` or an object defines it; `type =
  import` imports it, as `-u` does ("'imp' is imported by the linker
  configuration, but nothing exports it"). `addrsize = direct` or
  `absolute` (`abs`), not ld65's `zp`, `far` or `long`.
- **`-D sym=value`** (`--define`), the value as ld65 reads it (`$hex`,
  or C's `0x`, leading-`0` octal, decimal), any 32 bits. It overrides a
  weak symbol; defining a name an object or `SYMBOLS` also exports is an
  error. cmake takes `-D` as its own option, so tests use `--define`.
- **`%S`, `-S addr` (`--start-addr`) and `FEATURES { STARTADDRESS:
  default = addr; }`** exactly as ld65's: `%S` is `-S`'s address, else
  that of a `STARTADDRESS` earlier in the file, else $200, and that is
  all it does (in ld65 2.19 it is not an entry point). The default must
  be a number.
- **Memory areas' `define = yes`**: `__M_START__`, `__M_SIZE__`,
  `__M_LAST__` (the address after the last segment, not counting `fill
  = yes`'s padding) and `__M_FILEOFFS__` (the bytes written for the
  areas before it in its file). In the map they are `[linker
  generated]`, `START` and `LAST` labels, the others constants, as in
  ld65.
- **Which symbols count in library searches**, as ld65: `-D`'s symbols
  and `SYMBOLS`'s exports count as exported and its imports as imported,
  but weak symbols don't: a member that exports a weak symbol's name is
  linked, and its export is the one used.
- So the linker defines its symbols and finds its imports before placing
  the segments. Their order (the label file's): `-D`'s and `SYMBOLS`'s
  exports, the memory areas', the segments', the objects' exports, then
  the weak symbols nothing else defines.
- Not supported: `bank` (ca69 has no `.bank`), the `FORMATS` section,
  segment `type = overwrite`, and `CONDES`, unless a use appears.

**Load and run addresses** (`link.c`).

- `run = AREA`: a segment's bytes go where `load` places them, and its
  labels have run addresses. `__NAME_LOAD__` is the load address,
  `__NAME_RUN__` the run address; the map's segment list is at run
  addresses, as ld65's; S-records and Intel HEX have the bytes at their
  load addresses.
- Each area's segments are those that run or load in it, in `SEGMENTS`
  order. Where a segment runs, `start`, `offset` or `align` place it;
  where it only loads, `align_load` does. It takes up its size in both,
  so either can overflow.
- **Order.** ld69 aligns each piece at its run address (ld65 aligns
  pieces from the segment's start, and warns when that start isn't
  aligned enough), so a segment's size is known only once it is placed
  where it runs, and an area a segment loads in is placed after the area
  it runs in. Two areas that each need the other first are an error;
  the usual configurations (load in ROM, run in RAM) never make one.
- **Fill values.** Gaps between segments take the area's `fillval`; the
  space inside a segment (`.res`, `.align`, padding between pieces)
  takes the segment's `fillval`, by default its load area's.
- **A run area's image (differs from ld65).** ld65 leaves a segment that
  only runs in an area out of that area's file, so the bytes after it
  are no longer at their addresses' offsets (and likewise for `bss`).
  ld69 keeps an area's image at its addresses: the segment's space there
  is uninitialized.
- **`offset`** is a run address from the area's start. `start` and
  `offset` together are an error; `align` is taken with either (the
  address must be a multiple of it), where ld65 rejects it. An offset
  past the area's end, or before the segments ahead of it, is an error
  saying so.
- `align_load` is a power of two up to $10000, as `align` is (ld65 takes
  any number). Warnings, as ld65's: `align_load` on a segment that runs
  where it loads, and a `bss` segment that runs apart from where it
  loads.

**An entry point (decided).** ld65 has none for S-records or Intel HEX,
so ld69's is its own: `-e SYM` / `--entry SYM` (lwlink's option), a
symbol or a number from $0000 to $FFFF. A symbol is an import, as
`-u`'s: it pulls in the library member that exports it; its value must
be an address. Every S-record file ends with `S903<addr>` (`S9030000FC`
without `-e`), and every Intel HEX file has a type 05 record,
`:04000005` `0000<addr>`, before the end record (none without `-e`), as
SRecord 1.65 writes it. Type 03 is the 8086's CS:IP; lwlink's way (the
address in the end record) isn't what the standard defines. A link that
writes several such files writes it in each; raw binary has nowhere for
it. `-S` keeps ld65's meaning: a ROM's entry is its reset routine, not
the area's start.

**Label-file formats.** `--label-format vice` (with `-Ln`) writes
VICE's `al %06X .NAME` lines, as ld65 does (the value's 32 bits in at
least 6 hex digits; a scoped label by its plain name; cheap locals
`.@c`), for the same symbols in the same order as the generic file
(`--label-format generic`, the default). ld65 sorts the exports by name,
lists the `-g` labels in reverse and an exported label twice; otherwise
the lines are ld65's. emma65, a 65C02 emulator and debugger, reads this
format.

**Debug information in objects as built (milestone 9, task 4).**
`ca69 -g` writes what ld65's debug file needs, in four object sections
(`docs/OBJECT.md`, "Debug information"): symbols (id 7), lines (8),
scopes (9) and file sizes (10), each only if it has entries; without
`-g`, objects are as before. The assembler records lines and uses on
every assembly (`dbginfo.c`), since `.debuginfo` can turn `-g` on
anywhere, and writes them only if `-g` is on at the end.

- **Lines as ca65 records them.** While a statement is assembled, the
  line of the innermost file is active, and so is the body line each
  macro expansion and `.repeat` being read is at. A line that calls a
  macro, or ends a `.repeat`, has all the expansion's bytes; an
  `.include` line has none. A macro's body line is type 2 with the
  number of expansions open; a `.repeat`'s is type 0 with the number of
  `.repeat`s open. A body line read twice is one line with two spans.
  The lines written are those that made bytes or define or refer to a
  symbol written. **Lines ca65 keeps and ca69 doesn't:** those of
  `.endproc`, `.endscope` and `.endstruct` (which define ca65's hidden
  size symbols), and macro arguments' lines (type 3).
- **Symbols**: every label and constant (`=`, `.set`, members, `-D`'s)
  but unnamed labels, and each import, as ca65's debug symbols; an
  export is flagged. A variable is one symbol with its last value and
  the lines of all its definitions. A cheap local belongs to the symbol
  whose definition started its scope (ld65's `parent=`). Sizes as
  `.sizeof` gives them. Definitions and references record every line
  active; `.export` and `.global` count as references. A constant whose
  value names an import nothing else uses is written without a value,
  so that `-g` doesn't add an import the link would need.
- **Scopes**: the file's (its size the bytes of `CODE`, as ld65 gives
  the module's scope), `.scope`, `.proc`, `.struct`/`.union` and
  `.enum`, each `.scope` and `.proc` with a span in each segment it put
  bytes in.
- **Files**: the main file, included and `.incbin` files, each once,
  with its size; a translated source the original's. The file table's
  first entry is always the file assembled (cc65's reader needs each
  module's main file; the user's choice over writing the sizes section
  always).
- **Modification times (decided).** The debug file records each source
  file's, which ca65 reads with POSIX `stat`. ld69 writes 0, as
  libraries leave times out: standard C can't read them, and an object
  then depends only on its sources. The size is recorded.
- **`.dbg` (decided).** ca65's `.dbg` lets a compiler put its own
  source's lines and C symbols in the debug file. Left out unless a
  compiler for ca69 appears; `ca69 --dialect` already gives the
  original's lines. So there are no `csym` records, and no `type`
  records (no 6809 tool reads cc65's types; a later section could add
  them).

**The debug file** (`ld69 --dbgfile`, `dbgfile.c`): cc65's text format,
version 2.0, records as ld65 writes them: `version`, `info` (the
counts), `file`, `lib`, `line`, `mod`, `seg`, `span`, `scope` and `sym`.

- Ids are numbered module by module in the object's order (ld65's in
  ca65's hash order), so they differ but what they name doesn't.
- Files are told apart by name and size, each listing the modules that
  read it (size 0 without `-g`). A module is named by the object's file
  name without directories, or the member's, with `lib=` for a member.
- Segments: those the objects have, in the order objects first have
  them; `start` is the run address; `type=ro` only with `type = ro` in
  the configuration, as in ld65. `oname` and `ooffs` give the file and
  the offset there, none for `bss` or an area without a file. **`ooffs`
  in S-records and Intel HEX (decided)** is the offset in the image the
  records hold, counted as `__NAME_FILEOFFS__` is (cc65's reader wants
  `oname` and `ooffs` together or neither).
- Spans, each once, with no `type=`. Scopes with ld65's kinds; an
  anonymous one named as ca65 names it (`$anon-SCOPE-0001`,
  `$anon-PROC-0002`).
- Symbols: `scope=` or `parent=`, `def=` and `ref=`; an import is
  `type=imp` with `exp=` if the exporting module has debug information;
  others have `val=` (32 bits), `seg=` when the value is one segment's
  address plus constants (as ld65's `GetSegExprVal`), and `lab` or `equ`.
- **Address sizes (decided).** ld65 writes `zeropage`, `absolute`,
  `far` or `long`; ld69 writes `direct` or `absolute`, as everywhere.
  cc65's reader skips the value, so it reads ld69's files.

**Tests.** `tests/ca65/` (`cfgsyms`, `cfglib`, `deflib`, `startaddr`,
`stacksize`, `runload`, `offset`; images from ld65, long options in the
link files); link tests against lwasm (`tests/link/run`, a ROM copying
code and data to RAM; the entry point in both hex formats, checked with
`srec_info`; the VICE label file, checked against ld65's for the same
source); unit tests of the configuration, placement and the object
sections; `tests/link/dbgfile/` (its README says how the expected file
was checked against ld65's, and lists the differences; cc65's `dbgsh`
loads it). Acceptance, `ld69_link_mk2_dbgfile`: the Mk2 ROM assembled
with `-g` still links to `mk2.bin`, and `dbgfile_check` checks that each
export has `mk2.map`'s value and each label's lines made bytes at its
address.

### Documentation (milestone 10)

A user's manual for the suite, on the lines of cc65's documentation:
what each tool does, its options and features, how to build and install
the suite, and projects taken from start to finish. Read on the web
first, as a PDF second, so one PDF of the whole manual with bookmarks
is enough. The text is for its readers: what the tools do, not how they
were built.

**Format: Markdown, built with mdBook** (the user's choice, after
comparing emma65's mdBook book with Tali Forth 2's AsciiDoc manual):
the web matters more than the PDF, the project's notes are Markdown
already, and mdBook is one program with no Ruby or TeX behind it.

**Layout.** `docs/manual/book.toml`, `src/` (the chapters, ordered by
`SUMMARY.md`; a chapter not yet written is a draft, `[Title]()`, which
`print.html` leaves out), `theme/` (stylesheets for screen and print,
`highlight-ca69.js`, and `manual.js`, the footer) and `examples/`
(sources the chapters include, which ctest builds). The parts:
"Installing", "Getting started", "ca69, the assembler", "ld69, the
linker", "The other tools", "Editors" (milestone 13) and "Appendices"
(`docs/OBJECT.md` and `docs/LIBRARY.md` included whole, so they stay
the specifications that change with the code, written to read in both
places). The book is built into the build directory, never the source
tree.

**Building it.** A CMake target, `manual`, with `-DCA69_MANUAL=ON` (off
by default, so the build never needs mdBook, Chrome, Python or pandoc):

- The HTML, then the link check, then the PDF, every time it is run.
  The title and footer carry the project's version (`book.toml`'s title
  is overridden through `MDBOOK_BOOK__TITLE`, so the theme needs no copy
  of mdBook's `index.hbs`).
- **The PDF** is mdBook's `print.html` printed by headless Chrome
  (`--generate-pdf-document-outline` turns headings into bookmarks).
  `print.html` gives every chapter an `h1` and has no headings for the
  parts, so its outline would be flat: `tools/manual-pdf.py pdf` reads
  `SUMMARY.md`, moves each chapter's headings down by its depth, puts
  each part's title before its first chapter, adds a title page and page
  numbers, and prints that in the light theme. Headings deeper than `h6`
  stay `h6`, so chapters keep their own headings shallow. No
  `mdbook-pdf` backend: it prints through Chrome too, and would need the
  same fix.
- **The link check** (`manual-pdf.py check-links`): mdBook 0.5.4 says
  nothing about a link to a missing page or heading, so the script
  checks every built page's links within the book.
- **Man pages**, one per tool, written for the purpose in
  `docs/man/NAME.1.md` and made by pandoc (`--from markdown-smart`, so
  `--` stays two hyphens; the version in the footer, and the date the
  build is configured, which honors `SOURCE_DATE_EPOCH`, written as
  "November 25, 2026" since mandoc's lint doesn't parse escaped ISO
  dates). They are their own target, `man`, part of every build that
  finds pandoc (needing only pandoc, not the manual's tools, so that a
  plain build and `cmake --install` give `man ca69`), and left out,
  with a message when configuring, when it isn't found or
  `-DCA69_MAN=OFF`; `manual` depends on it and requires pandoc.
  `cmake --install` installs them when made. (They were first made
  only by `manual`, so the README's build installed none.)
- **Highlighting.** mdBook's highlight.js has no grammar for ca69 or
  ld69 configurations; `theme/highlight-ca69.js` registers both and
  highlights those blocks again, since highlight.js runs before an
  `additional-js` file loads. Its words come from the opcode table and
  the scanner.

**Kept true by tests**, so the manual can't drift from the tools:

- Every complete example is a file under `docs/manual/examples/` that
  the chapters include (whole, between `ANCHOR` markers, or by line
  range); ctest assembles and links them and compares their output with
  the files the chapters show (`manual_*`). A listing is compared but
  for its first line, which has the version (`manual_listing.cmake`).
- `manual_*_options`: each option in a tool's `--help` is in its
  chapter on options, and `manual_*_man_options`, in its man page
  (`manual_options.cmake`). `manual_ca69_keywords`: each keyword in
  `scanner.c` has an entry in the directive reference, and each entry is
  a keyword (`manual_keywords.cmake`). These are `cmake -P` scripts
  without mdBook, so they run in CI. (A script run with `cmake -P` gets
  CMake's old policies unless it sets them; it does.)

**Installing.** Install rules put the tools in `bin` and `LICENSE` and
`README.md` in `share/doc/ca69`, with the man pages when made; there is
no uninstall target, as CMake has none (the chapter removes the files
in `install_manifest.txt`). The chapter tells users to make a Release
build; the default stays Debug. The `install` test installs into the
build tree and runs the installed tools, and checks that the man pages
are installed if made and not otherwise; CI's Linux GCC job installs
pandoc so that one job makes them. The chapter's steps were
followed as written on Debian 12, Ubuntu 22.04 (the oldest releases it
names) and Fedora, and on macOS; WSL2 wasn't checked.

**The chapters**, each statement about behavior checked by running the
tools (which corrected several): "Running ca69", "The source",
"Instructions and operands", "Expressions", "Symbols and scopes",
"Segments", "Macros and .repeat", "Conditional assembly", "Structures,
unions and enums", "Text and tokens", "Listings and debug information",
"Legacy dialects", "Differences from ca65" and the directive reference
("Directives": every keyword of the scanner, as directives, functions,
operators written as words, and ca65's words ca69 doesn't support, each
with an anchor); "Running ld69", "The configuration file", "Output
formats", "Libraries and finding files", "Map, label and debug files"
and "Differences from ld65", with an example ROM for a board with RAM
below $8000 and a 6850 ACIA at $A000 (`examples/ld69/`: a direct
segment, `run`, `bss`, vectors, a weak symbol, linked also from a
library); "ar69", "od69", "tr69" and "cl69"; and the appendices.
Mention ca65 or ld65 only where it explains something (why a feature is
accepted, or where ca69 differs), not to say that ca65 does the same.

**Getting started**, two chapters (the user's choice):

- **"A small 6809 board"**, the main one: a generic board (RAM at
  $0000, a 6850 ACIA at $A000, ROM at $E000) and a project of four files
  (`examples/start/`) taken through every step: the sources and
  configuration, assembling (with a mistake's message), the listing,
  linking to S-records, the map, a library, a failed link (the library
  before the object) and `od69` to see why, and a binary image for an
  EPROM. It isn't run, since there is no emulator of such a board to
  point everyone at. Its sources are short enough that listing lines fit
  the PDF's code blocks (about 76 columns).
- **"Extended BASIC on the CoCo"** (milestone 11): the Tandy Color
  Computer's BASIC translated with `tr69`, linked into ROM images, and
  run under XRoar, which anyone can run.

**Publishing** (the user's decision): the manual is on GitHub Pages,
`https://ceharris.github.io/ca69/`, since the repository was made
public. `.github/workflows/pages.yml`, after emma65's, builds the
`manual` target (mdBook pinned to the version used locally, pandoc,
the runner's Chrome; on x64, whose image has Chrome) and deploys the
HTML with the PDF beside it as `ca69-manual.pdf`, which the
introduction and the README link to. It deploys when `main`'s manual
changes, so the site shows `main`'s manual, not only a release's; a PR
that changes the manual runs only the build, which checks the links.
`ci.yml` takes `paths` with exclusions (`'**'`, `'!**.md'`,
`'!docs/manual/**'`, `'docs/manual/examples/**'`), since the examples
are built by ctest.

### The a09 dialect (milestone 11)

A second dialect for `tr69` and `ca69 --dialect`: a09, the 6809
assembler of L. C. Benschop and Hermann Seib, for the sources of the
Tandy Color Computer's ROMs; and the getting-started chapter on running
them.

**The sources** (`github.com/tomctomc/coco_roms`, commit 3bce10f):
`cocodefs.asm` (the CoCo's memory map, by `RMB` in `ORG` blocks that
make no bytes), `bas.asm` (Color BASIC 1.0 to 1.3 and 2.0, at $A000),
`extbas.asm` (Extended Color BASIC 1.0, 1.1 and 2.0, at $8000),
`disk.asm` (Disk BASIC 1.0 and 1.1, at $C000) and `supbas.asm` (Super
Extended BASIC 2.0, NTSC or PAL), 18,500 lines from the "Unravelled"
books. Its `Makefile` builds 14 images with a09 and checks each against
the original's SHA-1: an acceptance check byte for byte. It reads, for
each ROM, a symbol file a09 wrote (`-Y`, coco_roms' addition) from the
ROM before, with the version from `-D`. The repository has no license,
and the code is Microsoft's and Tandy's, so none of it is copied here:
a developer tool reads a checkout beside this one.

**What a09 does** (from `coco_roms`' `a09.c`, and checked with the
stock a09 1.61 and 1.68; 1.68 has every change the sources need, `FCS`
included, but `-Y`):

- Lines in Motorola's style: a label in column 1, no colon; `;`
  comments; `*` in column 1 for a comment line. Names may contain `.`
  and are case-insensitive (a09 upper-cases them). Only a name's first
  32 characters count (`maxidlen`; `SYMLEN` lowers it, and a09 doesn't
  reset it between its passes).
- Numbers `$` hex, `%` binary (16 bits), `@` octal, decimal; `'c`
  with its closing quote optional; `*`.
- Expressions with C's precedence, from the highest: unary `+ - ! ~`;
  `* / %`; `+ -`; `<< >>`; `< <= > >=`; `= == !=`; `&`; `^`; `|`.
  ca65's differs, so the translation adds parentheses where they group
  differently. a09 skips blanks before an operator.
- Directives the sources use: `ORG`, `EQU`, `SET`, `RMB`, `FCB`
  (values and strings), `FDB`, `FCC`, `FCS` (as `FCC`, the last
  character's high bit set; 1.68 only), `SETDP`, `END`, and `if` ...
  `else` ... `endif` (85 blocks, all `if NAME<N` or `if NAME>N`).
- `END` ends the assembly wherever it is; in the sources it is each
  file's last line.
- Stock a09's `-D` defines nothing a source can use; a file of `EQU`s
  read first does the same.
- `FCB` keeps a value's low byte and `FDB` its low 16 bits, without a
  word. A forward reference gets the larger form; a known address in the
  direct page (`SETDP`, 0 by default) is direct. A known offset of 0
  written as an offset (`0,X`) is a 5-bit offset of 0, not `,X`. `>`
  forces extended addressing (1,369 operands).
- **Two a09 bugs:** it doesn't reset its `SETDP` page between passes,
  so a direct operand before a later `SETDP` phases; and a forward
  `,PCR` phases too. The CoCo sources do neither; `tests/a09` avoids
  them (its README).

**Questions settled** (by the user, as proposed):

1. **One translation per version.** `tr69 -D NAME=VALUE` (and
   `--define`, since cmake takes `-D`) gives the values a09's `-D`
   would; the translation has the lines of the branches taken, and those
   of the others as comments, so it is exact for one version (which
   names a line uses before they are defined, and so its sizes, can
   differ between versions). Keeping `.if` would need each line's sizes
   right for every version, which a09 never had to make them.
2. **Several files read as one source**, as a09 reads its command line,
   with `END` ending its own file only, so `tr69 --dialect a09 -D
   VERBAS=20 -D VEREXTBAS=11 cocodefs.asm bas.asm extbas.asm` translates
   the three and one link writes both ROMs. (Not a symbol file, which a
   label file can't give, nor modules, whose imported names would be
   sized without their values.)
3. **The reference a09** is the stock a09 1.68 (GPL), for
   `tests/a09/`: given the versions as `EQU`s it builds all 14 images
   to their SHA-1s. Not `coco_roms`' own `a09.c`, which has no license.
4. **Scope**: what the CoCo sources use, plus a09's syntax around it
   (all its operators, numbers and comments). Its macros, `INCLUDE`,
   `DUP`, `IFC`/`IFD`, `PHASE`, local labels (`1B`), relocating mode
   and TSC and GNU options are errors that name the feature ("a09's
   MACRO isn't supported"). The manual's `tr69` chapter lists what the
   dialect leaves out.

**The dialect as built** (`src/tr69/a09.c`, beside `as9.c`; what they
read alike, a source line and walking each file's lines, is in
`tr69.c`, but not their operand reading, since a09's scanner differs):

- **Two passes.** The first follows the conditionals (from `-D` and the
  `EQU`s and `SET`s before each `if`), so it knows which lines this
  version assembles and which names they define and how often. The
  second translates them: skipped lines and the `if`, `else` and `endif`
  lines become comments (keeping the rest's columns). An `if` whose
  value tr69 can't work out is an error.
- **Names** are written as in the source, with `.` after the first
  character as `_`, and the translation starts with `.case -`, so ca69
  folds case as a09 does. `-D`'s names are defined first, `NAME = VALUE
  ; from -D`. A use spelled otherwise than its definition within the
  first 32 characters is written as the definition is, with a warning;
  two definitions a09 takes as one name are an error, as is a `SYMLEN`
  below 32.
- **Expressions**: `%` is `.mod`, `!=` is `<>`, `==` is `=`, unary `!`
  is `(!x)`, octal is written in hex, and a binary number keeps 16
  bits, as a09's `short` does.
- **Directives**: `ORG`, `EQU`, `SET` (`=` when the name is set once in
  this version, `.set` when more), `RMB`, `RZB`, `FILL`, `FCB`, `FDB`
  and `FCW`, `FCC`, `FCS`, `SETDP`, `END` (a comment, after which the
  rest of its file is too), and the listing's as comments.
- **Addresses**: tr69 knows the address after an `ORG` as far as lines
  that only reserve space, so names given to addresses that way have
  values an `ORG` can use (`supbas.asm`'s `ORG DOSBAS`).
- **Sizes**: a name defined later gets `>`; a known offset of 0 is
  `<<0,R` (5 bits), or `[<0,R]` indirect; and `SETDP` is a comment,
  with tr69 forcing `<` or `>` where a09's page chooses otherwise than
  ca69's page 0. ca69's `.setdp` wouldn't do: under it ca69 rejects a
  forced direct address outside the page, which a09 takes, keeping its
  low byte. Values a09 cuts down get `.lobyte()` or `.loword()`.
- **`ca69 --dialect a09 -D NAME=VALUE`**: the `-D` values go to the
  translation, which defines them; the assembler doesn't define them
  again. With `as9`, `-D` defines constants for the assembler.

**Tests.** `tests/a09/` (expressions, data, conditionals with `; -D`
lines, instructions, `SETDP`, names) against a09 1.68's S-records
(`tools/a09ref.py`), both through `tr69` and `ca69 --dialect`
(`a09_dialect_NAME_assemble` runs ca69 directly, since `cmake -P` would
take `-D`); `tr69_a09_*` command-line tests.

**Acceptance** (`tools/cocorom_check.py`): the 14 images from
`../coco_roms` in ten builds (Color BASIC 1.0 to 1.3, Extended BASIC
1.0 and 1.1, Disk BASIC 1.0 and 1.1, and the CoCo 3's NTSC and PAL),
each build's files read as one source with the versions from `-D`, the
ROMs below the one built at 2.0 as the Makefile's symbol files are.
Both through `tr69` and `ca69`, and through `ca69 --dialect a09` on the
files written end to end (leaving out an `END` that is a file's last
line, but in the last file). A configuration for ROM images is written
from the translation's: each segment that makes bytes goes to a memory
area of the ROM's size, `fill = yes`; the CoCo 3's 32K images are a
second link of the same object. Each image is compared with the
Makefile's SHA-1; `--out DIR` keeps them, for XRoar.

**Getting started on the CoCo** (`start-coco.md`): builds the CoCo 2's
Color BASIC 1.3 and Extended Color BASIC 1.1 from one translation,
links it with `examples/coco/coco.cfg` (each ROM a binary file of its
own), and runs it with `xroar -machine coco2bus -bas bas13.rom -extbas
extbas11.rom`. None of the ROMs' code is quoted. Checked under XRoar
1.13.1 headless (`-ui null -trap pc=0xa171 -trap-snap`, the text screen
read from the snapshot's RAM): the banner and the chapter's examples
give what it shows, and XRoar recognizes the images by their CRCs as
Tandy's. `manual_start_coco` links a stand-in for the sources
(`tests/data/coco/standin.asm`) with `coco.cfg` and checks the images.

### The asmb dialect (milestone 12)

A third dialect for `tr69` and `ca69 --dialect`: TSC's 6809 assembler
under FLEX (`ASMB`), documented in `reference/flex_assembler.pdf`
(TSC's "FLEX Assembler", 1979), with ld69 writing FLEX binaries.

**The sources.** flexemu (`github.com/aladur/flexemu`, GPL-2.0) has
`src/tools/cputest.txt` (W. Schwotzer's 6809 CPU validation, 1,782
lines) and FLEX disk images: `source.dsk` holds 35 sources, most with
the `.CMD` binary built from them, a corpus with images to compare;
`system.dsk` holds FLEX and `ASEMB.CMD`, TSC's assembler itself. ASMB
in flexemu makes `CPUTEST.CMD` from `cputest.txt` byte for byte. None
of it is copied here (flexemu is GPL-2.0, and the disks hold TSC's
programs): developer tools read a checkout beside this one.

**Why not a09 as the reference.** a09 1.68's TSC mode (`-OTSC`) isn't
ASMB: it keeps C's precedence, makes 1 of a relation (ASMB: all ones),
keeps names past 6 characters, and builds 13 of the 28 corpus images as
their `.CMD`s.

**ASMB, as checked** (with ASMB in flexemu, `tools/asmbref.py list`,
where the manual is silent or wrong):

- Lines: a label in column 1 (a letter or `_`, then letters, digits and
  `_`; no colon), else a blank there; `*` or an empty line is a
  comment. Fields are separated by blanks and the operand has none, not
  even in parentheses, so the comment is whatever follows it; an
  instruction without an operand takes the rest as comment.
- Names are **case-sensitive**, and **only the first 6 characters
  count** (`LONGLABEL` and `LONGLA` are one name). Mnemonics,
  directives and registers are case-insensitive.
- Numbers `$` hex, `%` binary, `@` octal, decimal; `'c`, `''` is `'`,
  and a `'` that ends the operand is $0D; `*`; `$`, `%` and `@` alone
  are 0.
- **Expressions**, from the highest precedence: parentheses; unary `+
  -` (one, and `!` before it); `<< >>`; `* /`; binary `+ -`; the
  relations `= <> < > <= >=`; `!`; `&` and `|`, together, left to right
  (`2+3<<1` is 8, `1|2&4` is 0). All in **16 bits, unsigned**: `/`,
  `>>` and the relations are unsigned, results wrap, `x/0` is $FFFF, a
  relation is $FFFF or 0, and `!` complements 16 bits.
- `*` in a data list is the statement's address for every value
  (`FDB *,*` at $200A is `200A 200A`).
- `FCB` and `FDB` keep the low 8 or 16 bits without a word; an
  immediate cut down, and `<` before an address outside the page
  (keeping its low byte), give warnings.
- **Sizes**: a name defined later makes an address extended, an offset
  16 bits and a `,PCR` 16 bits, even for a value of 0; a known offset is
  none for 0 (`0,X`, `[0,X]`), else 5, 8 or 16 bits, as signed 16-bit
  values (`$FFFF,X` is `-1,X`); a known `,PCR` that fits is 8 bits; `<`
  and `>` force 8 or 16 bits; `0,X+` is `,X+`. `SETDP $30` makes $30xx
  direct; `SETDP` without a page makes every address extended, `<`
  included.
- Directives: `ORG`, `END [address]` (the transfer address), `RMB`,
  `FCB`, `FDB`, `FCC` (strings and values mixed, `FCC 'TEXT',$D,$A`; a
  doubled delimiter is an error), `EQU`, `SET`, `REG` (`$DD` in the high
  byte and a register list's postbyte in the low), `SETDP [page]`,
  `ERR`, `RPT n` (the next line, n times), `LIB` (an included file,
  whose `END` is ignored), the listing's directives, and the
  conditionals `IF`, `IFN`, `IFC`/`IFNC` (two strings, delimited or
  not), `ELSE`, `ENDIF`. Lines after `END` aren't read.
- Macros: `NAME MACRO` ... `ENDM`; parameters are text, `&1` to `&9`
  anywhere in a line, `&0` the call's label, `\&` a literal `&`;
  `EXITM`; `DUP n` ... `ENDD`; IF-skips (`IF expr,n`); definitions
  inside macros; a macro may replace a mnemonic. Command-line parameters
  `&A`, `&B`, `&C` are substituted into every line read.
- Instructions: the 6809's, plus the 6800's forms (`LDA A`, `LDAA`,
  `PSH A`, `STA X` for `,X`, `CPX`), the 6801's (`ASLD`, `LSRD`, `PSHX`,
  `PULX`, `LDAD`, `STAD`), conveniences (`BEC`, `BES`, `CLF`, `CLZ`,
  `SEF`, `SEZ`) and 6800 instructions it simulates: `ABA`, `CBA`, `SBA`
  are `PSHS B` then `ADDA`, `CMPA` or `SUBA ,S+`; the flag instructions
  `ANDCC` or `ORCC`; `DES`, `INS`, `DEX`, `INX` `LEAS`/`LEAX ±1`; `TAB`
  and `TBA` a `TFR` then `TSTA`; `TAP`, `TPA`, `TSX`, `TXS` a `TFR`;
  `WAI` `CWAI #$FF`; `ASLD` `ASLB` then `ROLA`; `LSRD` `LSRA` then
  `RORB`. ASMB has no `CLRD`, `CPY` or `CPU`.
- Output: a FLEX binary (records of `$02`, address, length and bytes,
  and `$16` with the transfer address), or S-records.

**Questions settled** (by the user):

1. **The reference assembler** is TSC's ASMB itself, run in flexemu in
   terminal mode (a developer tool, like as9 and a09). Not a small FLEX
   of our own on usim, nor a09's TSC mode.
2. **Macros are expanded by tr69**, not translated to ca65's `.macro`:
   exact by construction, and the only way to give IF-skip loops and
   `&1` inside names their meaning.
3. **Names past 6 characters**: each symbol is found by its first 6
   characters and written in its definition's spelling. A use spelled
   otherwise (`TPARITY` for `TPARIT`, as flexemu's `rcvfile.txt` has
   it) is written as the definition is, with a warning naming both; a
   second definition with another spelling is an error, as in ASMB
   ("multiply defined").
4. **FLEX binaries from ld69**: `format = flex`, ld69's own, so the
   acceptance compares binaries and the output loads under FLEX.
5. **The dialect's name** is `asmb`, the assembler's command, as `as9`
   and `a09` are named.

**ld69's FLEX binaries.** `format = flex` in `FILES`: for each run of
initialized bytes, records of `$02`, the address, a count and up to 255
bytes (flexemu's own writer's length; ASMB writes 196), nothing for
gaps, and with `-e` the transfer address (`$16` and the address) last.
No padding to a sector. Tests compare FLEX binaries as memory and
transfer address with `image_compare` (`tests/support/`, which reads
S-records or FLEX binaries by their first byte, skipping a FLEX
binary's trailing zeros as FLEX's loader does), not record by record.

**The dialect as built** (`src/tr69/asmb.c`, two passes as `a09.c`,
with its own line reading: `&A`-`&C` substituted into each line,
`RPT`'s repetitions, `LIB`'s files, and macro expansions).

- **Expressions** keep ca69's value equal to ASMB's in its low 16 bits,
  and cut it down with `.loword()` where the high bits matter: before
  `/`, `>>` and the relations, from the range each value is known to be
  in (an address's being $0000-$FFFF), and where a value is used after
  an operator that may take it past 16 bits. An address plus or minus a
  constant is taken to stay in 16 bits; if it doesn't, ca69 reports the
  value out of range rather than making other bytes. A relation is
  `(a<b)*$FFFF`, `!` is `~` over all that binds at least as tightly as
  the relations, `x/0` is `$FFFF`, a number past 16 bits is its low 16.
- **Directives**: `SET` is `.set` when set more than once; `REG` is `=
  $DDxx`; `RPT` writes the next line again (ASMB ignores it before a
  conditional, `LIB`, `RPT` or `END`); `ERR` is `.error`; `END address`
  is `__TRANSFER = address` and `.export __TRANSFER`, and the
  configuration's comment says to link with `-e __TRANSFER`.
- **`LIB`** reads its file where it is named, up to 12 deep: the FLEX
  file spec without its drive, with `.TXT` if it has no extension,
  beside the file that names it, in lower case, as written or in upper
  case. Its lines keep their own file and line numbers in the line map.
- **`&A`, `&B` and `&C`** come from `tr69 -D A=TEXT` (or `ca69 --dialect
  asmb -D A=TEXT`), or are nothing; `\&` before one of them is `&`.
- **Conditionals** tr69 can tell are comments, as in the `a09` dialect.
  One on a value it can't tell (`*` after code) is emitted for ca69,
  and its branches may define no names. ca69 can't take `*` in a `.if`
  where instruction sizes are still open (`cputest.txt`'s `IF
  *>$BFFF`), so an emitted `IF` whose branches hold only `ERR`s makes
  each `.assert !(test), error, "..."`, checked once addresses are
  settled; any other is `.if`.
- **Sizes.** tr69 writes a prefix only where ca69 would choose otherwise
  than ASMB: `>` before a name defined later, and before every address
  after `SETDP` without a page. A known offset of $8000 or more is
  written less $10000. **`SETDP page`** is ca69's `.setdp page`, under
  which ca69 makes an address it knows to be in the page direct, as
  ASMB does, even after code, where tr69 can't work addresses out (the
  a09 dialect's way would need every address). A `<` before a known
  address outside the page is written in the page
  (`<.lobyte($1234)+$C100`), with a warning. An `EQU` of a name defined
  later is sized by ASMB in a way of its own; tr69 leaves that to ca69,
  which no corpus source needs.
- **The 6800's forms** join the accumulator to the mnemonic, and the
  6800's and 6801's names become the 6809's; the simulated instructions
  become ASMB's 6809 instructions, one line each, the first with the
  label and the original as a comment. `PSHS #value` keeps the low byte.
- **The configuration** is a FLEX binary's; an `ORG` block with labels
  alone is `optional = yes`, since ca69 writes no segment for it.
- Out of scope, each an error naming it: RELASMB's and CRASMB's
  additions (relocation, `GLOBAL`/`EXTERN`, sections).

**The asmb dialect's macros as built (milestone 12, task 4).**

- **Where they are expanded.** In the line reader, beneath both passes,
  so each pass sees an expansion's lines as a file's. Macros are defined
  anew in each pass; a `MACRO` in a skipped branch defines nothing.
- **Definitions.** Comment and blank lines in them are dropped (an
  IF-skip doesn't count them). A macro's name is found by its first 6
  characters in any case, before mnemonics and directives. A second
  definition is an error. A definition is written as comments.
- **Calls.** The call is a comment, then its label alone (ASMB defines
  it at the address as well as making it `&0`), then the expansion's
  lines. Parameters are separated by commas, each up to a comma or a
  blank, or between `"`s, which are dropped; a `'` is no delimiter.
  `RPT` before a call repeats the call.
- **A parameter the call leaves out is empty**, as the manual says,
  with a warning. ASMB itself puts in text left by earlier calls, which
  no translation can reproduce; the corpus gives every parameter it
  uses. (The user merged this without comment, so it stands.)
- **IF-skips** skip when the condition holds; `+n` goes to the line
  `n+1` after, `-n` to the line `n` before, counting the lines kept;
  past the last line the expansion ends, before the first it goes to
  the first. In a skipped branch an IF-skip nests as an IF. An
  expansion that reads more than a million lines is an error.
- **`EXITM`** ends the expansion, closing the IFs it opened. **`DUP n`
  ... `ENDD`** repeats its lines 1 to 255 times, not nested. Outside a
  macro, `EXITM`, `DUP`, `ENDD` and `ENDM` are errors; `LIB` in a macro
  is one.
- **Messages** from an expansion's lines are at the definition's
  lines, with a note at each call; the line map gives all of an
  expansion's lines the outermost call's line, so `ca69 --dialect`'s
  messages and `--dump-lines` show the call.
- **Where ASMB fails**: a call inside a definition, and a parameter as
  the mnemonic or in the label field of a definition's line, are errors
  in ASMB's second pass, though its manual's example uses one. tr69
  expands them; `tests/asmb/` leaves them out.

**`ca69 --dialect asmb -D A=TEXT`** gives `&A`-`&C`, so ca69 reads
`-D`'s arguments once the dialect is known (`tr69_parse_parameter`
parses them for both tools): with `as9` or no dialect `-D` defines
constants, with `a09` a09's values.

**Tests.** `tests/asmb/` (`asmb_NAME` and `asmb_dialect_NAME`): ASMB
sources with ASMB's FLEX binaries (`tools/asmbref.py`, with `* -D
NAME=TEXT` lines for ASMB's command line and `.txt` files for `LIB`);
`tr69_asmb_*`; `ld69_link_flex_asmb` (`tests/link/flex.s` against
`flex.cmd`, which ASMB made from `flex.asm`).

**Acceptance** (`tools/flexcheck.py`): for each source on
`source.dsk` (and `cputest.txt`), ASMB's binary (made in flexemu), then
ld69's through `tr69` and through `ca69 --dialect asmb`, compared as
memory and transfer address; where ASMB's differs from the disk's
binary it says so without failing. Then ld69's `CPUTEST.CMD` runs in
flexemu and must print "All Tests succeded". The result: of 34 sources,
ASMB assembles 31, and all 31 give ASMB's binary both ways; ld69's
`CPUTEST.CMD` passes. The three ASMB doesn't assemble are
`checkrnd.asm` (`CLRD`), and `form68.txt` and `test68.txt` (blanks in
parentheses: made by another assembler). ASMB's binaries differ from
the disk's for `keytest.asm` and `gotoxy.txt`.

### The VS Code extension and cl69 (milestone 13)

An extension for Visual Studio Code that supports ca69 sources and
ld69's configuration files, "similar in capability" to Cole Campbell's
*ca65 Macro Assembler Language Support* (`tlgkccampbell/code-ca65`,
MIT): a grammar for sources, problem matchers for `ca65` and `ld65`,
and build tasks that run `cl65`; no support for ld65's configurations,
no hovers, completion, outline or go-to-definition. And `cl69`, a
driver for ca69 and ld69, which the build tasks run.

**Decided by the user:**

1. **In this repository**, in `editors/vscode/`, so the grammar's word
   lists are checked against ca69's scanner and opcode table, and the
   hover text is taken from the manual and the opcode table.
2. **Scope: parity, plus editor help, without a language server.**
   Everything the ca65 extension does, for ca69 sources *and* ld69's
   configurations, plus hover, completion, an outline, folding and
   go-to-definition, all from the text. A language server (ca69's
   errors as you type, symbols across the workspace) is a possible
   later milestone.
3. **Files.** ca69 sources are `.s`, `.inc` and `.s69`; `.asm` is left
   alone, since here it means the legacy dialects. An ld69
   configuration is a `.ld69` file, or a `.cfg` whose content shows it
   is one: VS Code's own `properties` language claims `.cfg`, and reads
   a `firstLine` pattern only when no extension matched, so when a
   `.cfg` opens as `properties` or `plaintext`, the extension reads it
   (`src/detect.ts`: after comments, a first word of `MEMORY`,
   `SEGMENTS`, `FILES`, `SYMBOLS` or `FEATURES` followed by `{`, within
   the first 4 KB) and switches it to `ld69-config`. The setting
   `ca69.detectLinkerConfigs` turns this off; `files.associations`
   always wins.
4. **Building: cl69 first**, then the extension's build tasks, which
   run it.
5. **cl69 runs ca69 and ld69 in its own process**: one executable, and
   portable C11, where spawning them would need `system()` or POSIX and
   Windows paths, and finding the tools.
6. **The extension's version** is ca69's (`PROJECT_VERSION`), checked by
   ctest, since it describes the tools of that version.
7. **Publishing**: a `.vsix` built locally while the repository was
   private; since it is public, on Open VSX (for VSCodium and Cursor)
   and the Visual Studio Marketplace under the publisher (and Open VSX
   namespace) `ceharris`. `.github/workflows/vscode-publish.yml` runs
   on a release's tag (or by hand for one): it checks that the tag is
   the extension's version, builds, tests and packages it, publishes
   to each marketplace whose token is a secret (`OVSX_PAT`,
   `VSCE_PAT`; one without is skipped, so either can come first), and
   attaches the `.vsix` to the tag's GitHub release.
8. **Legacy dialects in the editor**: not now; as9, a09 and asmb
   sources could each get a grammar later.
9. **The chapter**, "Editing in VS Code", is a part of its own,
   "Editors", after "The other tools", since the extension is not a
   tool the suite installs.

**The extension** (`editors/vscode/`), in TypeScript, compiled with
`tsc` into `out/`, with no bundler; its only runtime dependency is VS
Code's API. Like the manual, it is a developer tool for this
repository: the C build, ctest and CI's C jobs never need Node.

- **Languages**: `ca69` and `ld69-config`, each with a language
  configuration (comments, pairs, folding markers for block directives
  and `.if`/`.endif`; braces in configurations). Both turn off color
  decorators (`$FF0000` would show a swatch).
- **The ca69 grammar is made, not written whole.** Several rules need
  the same word lists, and TextMate can't name them once, so
  `syntaxes/ca69.template.json` has `{{name}}`s, the lists are in
  `syntaxes/words.json`, and `scripts/build-grammar.mjs` makes
  `ca69.tmLanguage.json` (not committed). Each kind of statement
  (instruction, directive, block, constant, structure member, macro
  call, label) is one rule whose `begin` takes the optional label and
  the first word, so a mnemonic colors only where a statement starts and
  registers and size marks only in instructions' operands; a word in
  the mnemonic position that is neither colors as a macro call. The
  6809's and 6309's mnemonics have scopes of their own.
- **The ld69 grammar**: sections, the names described, attributes, their
  keyword values, `%O` and `%S`, numbers and strings; `CONDES`,
  `FORMATS` and `bank` color as errors.
- **Problem matchers** `$ca69`, `$ld69`, `$tr69` and `$cl69`: all the
  tools print `file:line[:col]: severity: message`, so they share one
  pattern with separate owners. VS Code maps `note` to information
  itself, and `fatal error`, which it doesn't know, to the default,
  error. A message with no position stays in the terminal. A task
  should use one matcher: VS Code runs each of a task's matchers on
  every line, so two with the same pattern list each message twice.
- **Editor help**, all from the open file's text and the files it
  includes; nothing is assembled. Modules without VS Code's API, so
  `node --test` tests them: `src/source.ts` reads a source into scopes
  and symbols (labels, constants, `.set` variables, members, cheap
  locals, macros and their parameters, `.local` names, `.define`s,
  imports, exports, `.repeat` counters), includes and segment changes,
  and finds what a name refers to as ca69 does; `src/workspace.ts`
  finds included files as ca69 does (setting `ca69.includeDirs`);
  `src/config.ts` reads a configuration, as far as it goes, and tells
  what goes where the cursor is; `src/help.ts` makes the hovers' text.
  C comments are skipped whatever the features; `.case` and `-i` are
  not followed. `src/extension.ts` is the providers around them.
  - *Hover*: a directive's form and description from the manual's
    directive reference; a mnemonic's CPU, addressing modes and opcodes
    from `opcodes.c`, with a one-line description written for the
    extension (`data/mnemonics.json`); a symbol's defining line; a
    configuration's sections, attributes and values from the manual's
    chapter on configurations. `scripts/build-data.mjs` (in `npm run
    build`) makes `out/data.json` from those, failing if a mnemonic has
    no description.
  - *Completion*: directives, mnemonics and the file's symbols;
    sections, attributes and values in configurations.
  - *Outline*: labels and constants nested under the blocks that
    contain them, and `.segment` changes; a configuration's sections and
    entries.
  - *Go to definition*: in the file and the files it includes; for an
    imported name, the `.export` among the workspace's ca69 sources; in
    a configuration, from `load` or `run` to the memory area.
- **Build tasks**: a `cl69` task type (`file`, `config`, `args`) and
  the tasks it detects: `cl69 -c file`, "assemble *file*" (cl69 needs
  `-C` to link, having no targets' configurations as cl65 has), and
  `cl69 -C cfg file` for each configuration of the workspace folder.
  A task's `absolute: true` gives `-A` (in place of `-c` without
  `config`; with it, `-A -C cfg`), and for a source with a `.org` the
  extension detects "build *file* by its .org blocks", `cl69 -A file`:
  `-A` in a task's `args` would have been given with `-c`, and only
  assembled. A source's `.org` lines are found by `src/source.ts`'s
  scan, from its own text, so a `.org` only in an included file
  doesn't offer the task (`tasks.json` can still give it).
  `src/tasks.ts` makes the commands without VS Code's API. Settings
  `ca69.toolsPath` (may be relative to the workspace folder; the default
  is `PATH`) and `ca69.buildArgs` replace the ca65 extension's
  `cl65config.json`. Tasks use `$cl69`.
- **Tests**, none of which run VS Code itself (the providers' code is
  checked by hand): the grammars with `vscode-tmgrammar-test`
  (`test/grammar/`), the modules with `node --test`, and in ctest,
  without Node, `vscode_grammar_words` (`tests/vscode_words.cmake`:
  the word lists name every keyword in `scanner.c` and every mnemonic
  in `opcodes.c` and nothing else, `mnemonics.json` describes every
  mnemonic, and the extension's version is the project's).
- **CI**: `vscode.yml`, one ARM64 Linux runner with Node.js 22 (`npm
  ci`, `npm test`, `npm run package`), only when the extension or one of
  its inputs changes (the scanner, the opcode table, the directive
  reference, the chapter on configurations). Because it doesn't run on
  every PR, the ruleset for `main` can't require it.
  `tools/linux-ci/check.sh` has the same steps, its image taking
  Node.js 22 from `node:22-bookworm-slim` (Ubuntu 24.04's is too old for
  `node --test`'s globs and vsce).
- **The icon** (`images/icon.svg`, chosen by the user from four
  concepts): "69" with the 9 being the 6 turned half a turn, white and
  orange on navy; `icon.png` is its rendering for the Marketplace.
- **Packaging**: `npm run package` makes `ca69-VERSION.vsix`, with
  `LICENSE` copied in by `scripts/prepublish.mjs` and `out/data.json`,
  not `data/` or the scripts; `code --install-extension` installs it.

**cl69** (`src/cl69/`), a driver that follows cc65 2.19's `cl65`
(checked by probes and `src/cl65/main.c`), except where the user
decided otherwise: `cl69 [options] file...` assembles each source
(`.s`, `.s69`, `.asm`), then links all the objects with the `.o`,
`.obj`, `.lib` and `.a` files given, in order, and deletes the objects
it made unless `-c`.

- It takes `cl65`'s options that mean something here: `-c`, `-o`,
  `-C`/`--config`, `-g`, `-l`, `-m`, `-vm`, `-Ln`, `-u`, `-L`, `--cpu`,
  `--feature`, `-I`/`--asm-include-dir`, `--bin-include-dir`,
  `--asm-define`, `-Wa` and `-Wl` (lists split at commas),
  `--obj-path`, `--lib-path`, `--cfg-path`; and ld69's `-e` /
  `--entry` (the user's decision, 2026-12-04, after milestone 14: an
  `-A` program loaded through a monitor wants an entry point, and
  `-Wl -e,start` read as if `-e` were cl69's; cl65 has none, ld65
  having no entry point). `-e` without a symbol (the next word an
  option or a file, or none) is `-e start` (the user's decision): if
  nothing exports `start`, ld69 says so. Not `-t` (no targets),
  `-v`, or `-D` and the C compiler's options; ca69's and ld69's other
  options go through `-Wa` and `-Wl`.
- **Decided, differing from cl65:** options apply to every file,
  wherever they are written (cl65 assembles each source as it reaches
  it, so `cl65 -c a.s -l x.lst` writes no listing); `-c -o FILE` and
  `-l FILE` with more than one source are errors (cl65 gives each
  assembly the same file); and the objects made to link are deleted
  whether or not the build worked (cl65 leaves them after a failure).
  cl65's `--obj` files come first on ld65's command line; cl69's are
  linked where given. `--cfg-path` is cl69's own search.
- **As cl65:** each object beside its source; the output named after
  the first file, without its extension; stopping at the first step that
  fails, with status 1; "don't know what to do with" another kind of
  file; no files a warning, with status 0.
- **How it runs the tools.** ca69's and ld69's commands are
  `ca69_main()` and `ld69_main()` in `driver.c`, in the libraries
  `ca69driver` and `ld69driver`, which their `main()` and cl69 call.
  Their only global state is the diagnostics' counters, which each
  resets, and the source-file table, which grows harmlessly. No code
  calls `diag_fatal()`; `xmalloc` running out of memory is covered by an
  `atexit()` handler that deletes the objects.
- **Tests**: `cl69_driver` (`tests/cl69_check.cmake`) runs each case in
  a fresh copy of `tests/data/cl69/` and checks the files made and left,
  the images and the messages; `manual_cl69_options` and
  `manual_cl69_man_options`; `install` checks the installed `cl69`.

### Absolute sources (milestone 14)

**Goal.** Assemble and link a small program (an example, or code to
load into RAM through a monitor) from its source alone, with no linker
configuration to write: the source names no segment, and `.org` and
`.align` put its bytes where they go in memory. Today that takes a
configuration as well, since `.org` changes only the addresses code is
assembled for and the configuration places the bytes (see "`.org`").
ca65 has nothing like it (cl65's `-t none` places one segment at one
address), so this is ca69's own, modelled on what tr69 already does for
legacy sources' `ORG` blocks.

**Decided by the user:**

1. **An option turns it on**, `-A` / `--absolute`, in `ca69` and in
   `cl69`. Without it nothing changes.
2. **The output format** is cl69's `--format bin|srec|ihex`, or without
   it, `-o`'s extension: `.s19`, `.srec` or `.mot` is `srec`, `.hex` or
   `.ihx` is `ihex`, anything else `bin`.
3. **Bytes or reserved space before the first `.org` are an error**:
   every block has the address its `.org` gives it.
4. **One source a link** (with the files it includes): each module's
   blocks would have the same kind of names, and same-named segments are
   joined by `ld69`.

**ca69 `-A`.**

- Each `.org addr` starts a block: a segment of its own named from its
  address (`ORG_1000`), beginning with that `.org`, so its labels are
  constants and its sizes are known, as now. A block with nothing in it
  (one `.org` straight after another) is dropped.
- `.align` pads to a multiple of the address, as it does in any `.org`
  region.
- Errors: a statement that makes bytes or reserves space before the
  first `.org` ("code before the first .org"); `.segment`, the segment
  shortcuts (`.code`, `.data`, ...) and `.reloc`, which have nothing to
  place; and blocks that overlap, reserved space included, at the
  `.org` of the later block, with a note at the other. Checking them in
  ca69 puts the message at a line of the source, where ld69 could name
  only segments.
- `--ld-config FILE` writes the configuration for the blocks (below),
  for raw binary; it can be edited and given to ld69 or `cl69 -C`, as
  tr69's can. Without `-A`, `--ld-config` still needs `--dialect`.
- The listing, debug information and `--dump-code` are as for any
  source.

**The configuration.** One memory area, `MAIN`, from the lowest block's
address to $FFFF, written to `%O`, with each block's segment placed in
it at its address (`start =`), in order of address:

```
MEMORY {
    MAIN: start = $1000, size = $F000, file = %O, fillval = $00;
}
SEGMENTS {
    ORG_1000: load = MAIN, type = rw, start = $1000;
    ORG_1100: load = MAIN, type = rw, start = $1100;
}
FILES {
    %O: format = bin;
}
```

The one shape serves every format, because of what ld69 already
writes: a raw image runs from the area's start to its last initialized
byte, with gaps and reserved space between blocks as `fillval`, and
trailing reserved space not written; S-records and Intel HEX hold only
initialized bytes, at their addresses. (tr69's configuration, one area
per block, would put a raw image's blocks end to end.)

**cl69 `-A`.**

- With `-A` and no `-C`, cl69 assembles the source with `-A`, has
  ca69 write the configuration with the format and fill chosen, links
  with it, and deletes it, as it deletes the objects it made. With
  `-C`, the configuration given is used, as now.
- `--format bin|srec|ihex` (decided above) and `--fill N` (the
  `fillval` for a raw image's gaps, 0 to $FF, default 0) mean something
  only with `-A` and no `-C`; otherwise each is an error.
- More than one source, or any object or library given with it, is an
  error with `-A`. `-c -A` assembles only, as `-c` does.
- The entry point for S-records and Intel HEX is ld69's `-e`, which
  cl69 takes itself (`-e start`; see "cl69").
- So `cl69 -A -o prog.s19 prog.s` makes S-records from `prog.s` with
  one command.

**Documentation.** A section in the manual's chapter on ca69's
sources about absolute sources, with a complete example among those
ctest builds; the options in the chapters on ca69's and cl69's
options and in their man pages (which `manual_*_options` check); a
mention in getting started, as the quickest way to a file to load.

**As built (Task 1).**

- A label before the first `.org` is an error too, as are `*` and
  `.align` there (`.proc` makes a label), so a label on the first
  `.org`'s line is one: it would be at the address before the
  `.org`, and there is none. Only the first such error is reported.
- `.pushseg` and `.popseg` are allowed: going back to a block adds to
  its end.
- Two `.org`s to one address make `ORG_1000` and `ORG_1000_2`; an empty
  block isn't in the object (as any empty segment) or the
  configuration.
- The overlap error is "block $1004-$1004 overlaps block $1000-$1007",
  at the later block's `.org`, with a note at the other's.
- `-A` with `--dialect` is an error: the translation has its own
  segments.
- The images of the tests (`tests/data/absolute/`) were checked against
  lwasm's for the same program.
- cmake takes `-A` as its own option even after `-P`, so tests run
  through `run_and_compare.cmake` use `--absolute`.
- ca69's options in the manual and its man page, and a section,
  "Blocks placed by `.org` (`-A`)", in the chapter on segments, came
  with this task, since `manual_ca69_options` checks them.

**As built (Task 2).**

- cl69 has ca69 write the configuration (`--ld-config`) as
  `SOURCE.cl69.cfg`, beside the object, then changes its `fillval =
  $00;` and `format = bin;` to `--fill`'s and the format chosen, links
  with it and deletes it with the object, whether or not the link
  worked. A file already there is an error, not written over.
- `--format` and `--fill` are errors with `-C` or `-c` as well as
  without `-A`; `--fill` takes decimal, `$` hex or `0x` hex. `-o`'s
  extension is matched in lower or upper case (`.S19`), as sources'
  are.
- The one-source rule applies only when cl69 links: `-A -c` assembles
  any number of sources.
- The manual's complete example is `docs/manual/examples/ca69/blocks.s`,
  a program for a monitor with an exported entry point; ctest builds it
  with cl69 (`manual_ca69_blocks`; cmake takes `-Wl` as its own option
  too, so the test gives `--ld-args`), and its S-records match lwasm's.
  cl69's chapter has a section, "A program without a configuration
  (`-A`)", and getting started a pointer to it.
- The VS Code extension's build tasks are unchanged: a `cl69` task
  with `args` can give `-A`. (Wrong, as found later: a task without
  `config` also gives `-c`, so it only assembled; the task type's
  `absolute` property, below, settled it.)

**Tasks.**

1. ca69's `-A`: blocks, their errors, `--ld-config` for them;
   command-line tests (the blocks' segments and addresses with
   `--dump-code`, each error, the configuration written), and a link
   test of the configuration it writes, in all three formats; ca69's
   options in the manual and man page.
2. cl69's `-A`, `--format` and `--fill`; `cl69_driver` cases (each
   format, by option and by extension; the errors; nothing left
   behind); the rest of the manual (the complete example, cl69's
   chapter, getting started), the man page and their tests.

## Architecture

`CLAUDE.md`'s "Layout" lists each file's job; this is the shape.

### Common library (`src/common`)

Memory helpers, string buffers and interning, source positions and
diagnostics, file reading, the 6809/6309 opcode table (tagged by CPU),
expression trees and their evaluation, and the object and library
formats (`objfile`, `objprint`, `libfile`).

### Assembler (`src/ca69`)

1. **Scanner** — ca65-style tokens with source positions, under the
   options for how text is read. It is context-free: unnamed-label
   references (`:+`), size prefixes (`b8:`) and the size-forcing use of
   `<`/`>`/`<<` are recognized by the parser, which uses each token's
   "whitespace before" flag to tell `bne :-` from `lda b8:-1,x`. Tokens
   are self-contained (text interned), so bodies can be stored and
   replayed as tokens.
2. **Input** — the stack of files, macro expansions, repeats, define
   replacements and token-function results being read; `.define`
   replacement between it and the token reader, and the token functions
   as the reader's filter.
3. **Statements and directives** — the parser, conditionals, macros,
   structures; `<`/`>` interpretation depends on the current mode.
4. **Symbol table** — scopes, cheap locals, unnamed labels, address
   size per symbol.
5. **Expressions** — constants folded; link-time values kept as trees
   for the object file.
6. **Instruction encoder** — every 6809 and 6309 addressing mode.
7. **Segments and fragments** — literal bytes, fixups, fills, and
   sizable instruction fragments, which layout relaxes.
8. **Output** — the object file, the listing, the debug information.

### Linker (`src/ld69`)

The configuration; objects and libraries (members linked only when
needed); placement; symbols; fixups and assertions; output as binary,
S-records, Intel HEX or FLEX binaries; the map, label and debug files.

### Librarian (`src/ar69`)

`ar69`'s operations, on the library model in `src/common/libfile`,
which `ld69` and `od69` read too.

### Translator (`src/tr69`)

A library (`tr69lib`), used by `tr69` and by `ca69 --dialect`: reads a
legacy source line by line, splitting fields with the dialect's rules
and the opcode table; parses operands by the dialect's expression rules;
tracks the symbols defined so far (for forward references) and the
`ORG` blocks (for segments and the linker configuration); and gives the
translated text with the source line of each output line. One file per
dialect (`as9.c`, `a09.c`, `asmb.c`), sharing `tr69.c`.

### Driver (`src/cl69`)

Calls `ca69_main()` and `ld69_main()` in its process.

## Testing

- Unit tests in C, run through ctest.
- **Golden instruction-encoding tests:** a developer tool
  (`tools/golden.py`, Python 3, standard library only; also the
  `golden-check` / `golden-update` targets with `-DCA69_LWASM_CHECK=ON`)
  assembles instruction lists with lwasm 4.23 and writes expected bytes
  to committed golden files (`tests/golden/README.md` has the format,
  which `tests/support/golden.c` reads too). Regular test runs compare
  only against the committed files: **no build- or test-time dependency
  on lwtools**, nor on any other reference tool (cc65, as9, a09, ASMB,
  flexemu, usim). Each reference's expected output is made by a
  developer tool and committed.
- End-to-end tests: assemble and link small programs and compare output
  images, maps and messages. `tests/run_and_compare.cmake` runs a
  command and compares its output with an expected file, so tests are
  portable to Windows without a shell.
- **The Mk2 ROM** (`tests/link/mk2/`): milestone 3's "real programs
  build", the SB 6809 Mk2's monitor ROM (the user's own), ported from
  lwasm syntax to ca65 syntax. Its image is identical to lwlink's build
  of the original. lwasm's `extern` in shared include files became
  `.global`, as ca65 requires; where lwasm's object mode assembles a
  constant address below $100 as extended (it assumes no direct page),
  the reference build forces it direct. MS BASIC, which the ROM includes
  as a binary, isn't copied: a 16-byte stand-in is used by both builds.
  Its README gives the port's rules and how the expected image was
  built.

### Validating the golden files

lwasm is mature and widely used, but not assumed to be bug-free. What
must be trustworthy is the committed golden data, validated in
milestone 1:

1. **Differential testing.** ca69's opcode tables were built
   independently from the Motorola and Hitachi datasheets. Agreement
   between ca69 and lwasm is strong evidence of correctness; every
   disagreement is resolved against the datasheets, and the correct
   bytes are recorded with a comment explaining the discrepancy.
2. **Manual review of high-risk areas**: indexed postbyte edge cases
   (zero offsets, the 5/8/16-bit boundaries, PC-relative offsets, which
   indirect forms are legal), and the 6309 extensions (W-register
   indexed modes, `TFM`, the bit instructions, `LDQ` immediate, extra
   register codes), where much was never officially documented and trust
   is lowest.
3. **No optimizer choices in golden data.** Golden lines force operand
   sizes, so the files record correct encodings, not lwasm's choices.
4. **Optional third check**: an independent disassembler (MAME's
   `unidasm`) can catch errors ca69 and lwasm share.

## Milestones

| # | Milestone | Done when |
|---|-----------|-----------|
| 0 | Skeleton: CMake project, common library, diagnostics, test harness, golden-file generator | `ctest` runs a trivial test |
| 1 | Scanner, expressions, full 6809/6309 instruction encoder | Golden tests pass for every opcode and addressing mode; all ca69/lwasm disagreements resolved against the datasheets; high-risk areas reviewed by hand |
| 2 | Relocatable segments, `.segment`, `.import`/`.export`; object format, `od69`, minimal `ld69` | Two modules assemble, link, and produce a correct image |
| 3 | Core ca65 features: direct segments and address sizes, `.global`, `.org`, data directives, `.include`/`.incbin`, `.setcpu`, `.if`, macros, cheap locals, unnamed labels, `.setdp`, `.assert`; `bss` in `ld69` | Real programs build |
| 4 | Listing, S-record and Intel HEX output, map file, label file | Output loads in an emulator |
| 5 | Scopes and data structures: `.proc`/`.scope`, `.struct`/`.union`/`.enum`/`.tag`/`.sizeof`, `.set`, `.referenced`, segment and CPU shortcuts; tests compared with ca65 | Each feature gives the symbol values and bytes ca65 2.19 gives |
| 6 | Text and tokens: `.repeat`, `.define`, token and string functions, `.match`, `.charmap`, ca65's text features, the small directives | Likewise |
| 7 | Translating legacy sources: `tr69` and `ca69 --dialect`, the `as9` dialect; `--ld-config` | `ExBasROM.asm` translates to as9's bytes, and `msbasic.s` to `msbasic.bin`, which the Mk2 runs |
| 8 | Libraries: `ar69` and its format; `ld69` linking only the members a program needs; `.forceimport` | A program links against a library of the Mk2 ROM's modules to the same image as from the objects |
| 9 | Linker features and debug information: configuration expressions, `SYMBOLS`, `-D`, `%S`, memory areas' symbols, `run`/`offset`/`align_load`/`fillval`, an entry point, `--dbgfile`, VICE labels | Each as ld65 2.19, where ld65 has it |
| 10 | Documentation: a user's manual (HTML and PDF) and man pages | The manual builds with no broken links, covers every option and keyword (tests), and its getting-started project builds |
| 11 | The `a09` dialect, for the CoCo's ROM sources; getting started on the CoCo | Each of `coco_roms`' 14 ROM images builds to its SHA-1, and Extended Color BASIC runs under XRoar |
| 12 | The `asmb` dialect, for TSC's FLEX assembler, with its macros; FLEX binaries from `ld69` | `cputest.txt` and flexemu's `source.dsk` sources build to the FLEX binaries ASMB makes |
| 13 | A VS Code extension for ca69 sources and ld69 configurations; `cl69`, a driver | The extension highlights, explains and builds sources, checked against ca69's keywords and mnemonics; `cl69` builds a program in one command |
| 14 | Absolute sources: `-A` in `ca69` and `cl69`, `.org` placing bytes with no configuration to write | `cl69 -A` makes a raw image, S-records and Intel HEX from a source with several `.org` blocks, each at its address |

All fourteen are done. Each was split into
tasks, each its own PR; the PRs and their history are on GitHub.

## Current status

*Updated 2026-12-04 (#118 merged; release 1.1.1).
Update this section whenever a PR merges.*

**Milestones 0 to 14 are done**, each as tasks merged one PR at a time:

| # | PRs |
|---|-----|
| 0 | #1–#3; later #55 (`tools/linux-ci/check.sh`) |
| 1 | #4–#10 |
| 2 | #11 (plan), #12–#18 |
| 3 | #19 (plan), #20–#31 |
| 4 | #32 (plan), #33–#40; CI on ARM64 Linux only, macOS and Windows by hand (#34, #35, #37) |
| 5 | #41 (plan), #42–#45 |
| 6 | #46 (plan), #47–#50 |
| 7 | #51 (plan), #52–#54, #56 |
| 8 | #57 (plan), #58–#60 |
| 9 | #61 (plan), #62–#66 |
| 10 | #67 (plan), #68–#75 |
| 11 | #76 (plan), #77, #78, #98, #99 |
| 12 | #80 (plan), #81–#83, #100, #101 |
| 13 | #86 (plan), #87, #91–#94 |
| 14 | #112 (plan), #113, #114 |

Since then: the release check (#90: `.github/workflows/release-check.yml`
and `tools/linux-ci/check.sh --release`, run by hand before a release), the extension's icon (#102: "69" with the 9 being
the 6 turned half a turn, white and orange on navy; `icon.svg` is its
source, `icon.png` its rendering), and `tools/provenance.py` (#103),
the first item of `CLAUDE.md`'s checklist for making the repository
public, and the notes condensed for going public (#104).

**Release 1.0.0** (#105, tag `v1.0.0` on its merge, 2026-12-03): the
release check passed (run 47215291232), and so did CI on macOS and
Windows (run 47215503424); the manual and man pages built, their links
checked. `.version` is now $0100.

**The repository is public** (2026-12-03), after `CLAUDE.md`'s
checklist. Since then: the manual on GitHub Pages (#106,
`https://ceharris.github.io/ca69/`); a ruleset on `main` (a PR and CI
required, admins may bypass; the user's decision); Dependabot alerts
and private vulnerability reporting; and CI on macOS and Windows for
every PR (#107; the user's decision, now that runners are free, and
the ruleset requires those jobs too); and the VS Code extension
published (#108): 1.0.0 on the Visual Studio Marketplace by the user,
from the `.vsix` on the release, and on Open VSX by the workflow,
listed once the namespace `ceharris` was claimed and verified
(2026-12-04). The manual and the README install it from there (#109,
and on Open VSX, #110). The man pages are their own target, `man`,
made by every build that finds pandoc and installed with the tools
(#111): before, only the manual's build made them, so the README's
build installed none.

**Milestone 14**, absolute sources ("Absolute sources (milestone
14)"): `ca69 -A` and `cl69 -A`, so a source whose `.org`s place its
bytes builds with no configuration of the user's (`cl69 -A -o
prog.s19 prog.s`).

**Release 1.1.0** (#116, tag `v1.1.0` on its merge, 2026-12-04): a
minor version (the user's choice), for milestone 14 and `cl69 -e`, with
nothing that worked in 1.0.0 changed, and the object and library
formats unchanged. The release check passed (run 47327248600), and so
did CI on macOS and Windows (run 47326356746, and #116's own); the
manual and man pages built, their links checked. `.version` is now
$0101. The GitHub release's notes list what is new since 1.0.0. The
extension's 1.1.0 was published to Open VSX by `vscode-publish.yml`
(run 47327858817), which attached `ca69-1.1.0.vsix` to the release;
the user uploaded it to the Visual Studio Marketplace (2026-12-04).

**Release 1.1.1** (#118, tag `v1.1.1` on its merge, 2026-12-04): a
patch version for the VS Code extension's build task for `cl69 -A`
(#117), the user's request; the tools take the extension's version,
as `vscode_grammar_words` requires, and are otherwise 1.1.0's.
`.version` stays $0101. The release check passed (run 47331896374),
and so did CI on macOS and Windows (run 47332735462); the manual and
man pages built, their links checked. `vscode-publish.yml` (run
47332914101) published the extension's 1.1.1 to Open VSX and attached
`ca69-1.1.1.vsix` to the release; the user uploaded it to the
Visual Studio Marketplace (2026-12-04).

**Open PRs** (2026-12-04): none.

**Next:** no milestone is planned. What comes next is the user's to
choose.

**Fixes made** outside the milestones' tasks:

- **An LEA's extended indirect, `[n16]`** (issue #79, #84): the a09
  dialect takes `LEAX [$1234]`, as a09 1.68 does; the as9 dialect keeps
  its error, as as9 itself rejects the form, so `cputest.txt`'s `LEAY
  [REG161]` builds with the a09 and asmb dialects but not as9's.
- **Warnings of optimized GCC builds** (#88): GCC 13 to 15 warned about
  two places in tr69 only when optimizing; one was a real hang on a09
  names of 256 characters or more. It led to the release check.
- **`ld69 -D` as `ca69 -D`** (issue #85, #95; the user's decision):
  `-DNAME=VALUE` in one word, as ld65 2.19 takes it, as well as in the
  next; and a name alone as the value 0, as `ca69` does (ld65 rejects
  it; listed in the manual's differences from ld65).
- **a09's names are their first 32 characters** (issue #89, #96; the
  user's decision): see "The a09 dialect (milestone 11)".
- **`@vscode/vsce` 4** (#97), which needs Node.js 22, so the extension's
  stated minimum is 22.
- **`cl69 -e`** (the user's decision): ld69's entry point as a cl69
  option, given to ld69 as `-m` and the like are, and `start` when it
  has no symbol (#115).
- **A VS Code build task for `cl69 -A`** (#117): the `cl69` task
  type's `absolute`, and "build *file* by its .org blocks" detected
  for a source with a `.org` (see "The VS Code extension and cl69 (milestone 13)").
  In release 1.1.1.

**Fixes to make** (each a small PR of its own, when the user says):
none at present.

## Open questions

None at present. The questions settled so far are recorded with the
decisions they settled, marked "decided" or "the user's decision".
