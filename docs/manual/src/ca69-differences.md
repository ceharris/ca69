# Differences from ca65

ca69 follows ca65 2.19, the assembler of the cc65 suite, except where
this chapter says otherwise. Most of the differences come from the
CPU: the 6809 isn't the 6502. The rest are choices made where ca65's
behavior was judged a trap, or where it depends on how ca65 is built
inside.

## The CPU

- The instructions are the 6809's and the 6309's, with the operands
  of Motorola's and Hitachi's datasheets (see
  [Instructions and operands](ca69-instructions.md)). `.setcpu` takes
  `"6809"` or `"6309"`. The 6502 directives (`.a8`, `.a16`, `.i8`,
  `.i16`, `.smart`, `.p02`, `.pc02`, `.p816` and the like, and their
  conditionals, `.ifp02` and so on) aren't there.
- `<` and `>` before a value force an operand's size, as in Motorola's
  assemblers, rather than give its low and high byte. Use `.lobyte()`
  and `.hibyte()`, or `.feature lt_gt_bytes` for ca65's meaning.
- Data is big-endian, as the 6809 reads it: `.word`, `.addr` and
  `.dword` put the high byte first, and `.dbyt` is the same as
  `.word`. There is no little-endian word.
- The 6809's direct page takes the place of the 6502's zero page. A
  segment is declared `: direct`, not `: zeropage`; the directives are
  `.importdp`, `.exportdp` and `.globaldp`, not `.importzp`,
  `.exportzp` and `.globalzp`; and an address size is `direct` (or
  `dp`) or `absolute` (or `abs`), not `zp` or `zeropage`. `.zeropage`
  isn't there; write `.segment "ZEROPAGE": direct`.
- `.setdp` says what the DP register holds, so that ca69 can choose
  direct addressing for constant addresses, and the linker check it.
  ca65 has no such directive (see
  [The direct page](ca69-instructions.md#the-direct-page)).
- Exporting as direct a symbol whose value is absolute is an error;
  ca65 warns.

## Values and sizes

- Values are exactly 32 bits, and wrap around the same way on every
  computer.
- Addresses are 16 bits: code past `$FFFF` is an error, and so is a
  16-bit value outside -32768 to 65535. `.byte` takes -128 to 255, and
  `.word` -32768 to 65535; ca65 rejects negative values there.
- Operands whose size depends on a value defined later get the
  smallest size that fits, by laying the code out again until nothing
  changes. ca65 decides each size when it reads the line, so an
  operand that uses a name defined later gets the larger size; a
  forward reference to a direct symbol gets direct addressing in ca69.

## Segments and .org

- `.org` applies to the segment it is in, as with ca65's `.feature
  org_per_seg`, which ca69 accepts and can't turn off. By default in
  ca65, `.org` carries on into the next segment chosen.
- In an `.org` region, `.align` doesn't raise the segment's alignment.

## Symbols and scopes

- A name used in a scope is found in the surrounding scopes at once,
  when the line is read. ca65 looks there only at the end of
  assembly, so in ca65 `.if outer` inside a `.proc` can't use a
  constant `outer` defined outside it, and in ca69 it can. To keep the
  two from giving different bytes, defining a name in a scope after
  using the same name from a surrounding scope is an error in ca69
  (`.set` included). And in ca69, a use of such a name counts for
  `.referenced` and leaves `.defined` true; in ca65 it makes a new,
  undefined name in the inner scope.
- `.sizeof` of a scope can be used before the scope ends, and is 0
  for one with no bytes; ca65 makes both errors. A label on a line
  with `.org` or `.reloc` has size 0.
- Two scopes exporting the same name is an error when assembling;
  ca65 leaves it to the linker.
- `:=` defines a constant, as `=` does. In ca65 it defines a label.
- `.global name = value` and `.globaldp name = value` define and
  export, as `.export name = value` does.
- ca65's warning for an unnamed label that nothing refers to isn't
  given.

## Macros and text

- `.exitmacro` inside a `.repeat` in a macro ends the whole expansion
  at once. ca65 finishes the repeats first.
- `.sprintf` formats as C's `printf` does, on 32-bit values. ca65's
  own formatting pads `%s` and `%c` on the other side, and gives
  `%x`, `%X`, `%u` and `%o` of negative values differently.
- The token functions in a `.define`'s arguments aren't run before the
  arguments are split, so an argument such as `.concat("a", "b")`,
  whose commas are inside parentheses, must be written in braces:
  `{.concat("a", "b")}`.
- `.version` is ca69's version (`$0101` for 1.1), not ca65's.
- `.end` works in a macro's expansion too.
- `.include` can nest 32 files deep.
- A failed `.assert` is reported with its column as well as its line,
  and an empty message counts as none.

## Not in ca69

- Directives: `.macpack` (its packages are 6502 macros), `.fileopt`,
  `.autoimport`, `.condes`, `.constructor`, `.destructor`,
  `.interruptor`, `.bank`, `.bankbytes`, `.faraddr`, `.forceword`,
  `.dbg`, and the `.zeropage` and `zp` names above.
- Features: `labels_without_colons`, `dollar_is_pc`, `pc_assignment`,
  `ubiquitous_idents`, `force_range`, `bracket_as_indirect` and
  `long_jsr_jmp_rts`. The first few serve sources written for other
  assemblers, which `tr69` is for (see
  [Legacy dialects](ca69-dialects.md)).
- Options: `-t`/`--target`, `-mm`/`--memory-model`, `-s`/`--smart`,
  `-U`/`--auto-import`, `-W`, `-d`/`--debug`, `-v`/`--verbose`,
  `--create-dep`, `--create-full-dep`, `--large-alignment` and
  `--relax-checks`.

## The listing and the object file

- The listing's addresses have 4 hex digits rather than 6, and its
  depth column is wider, so lines start in the same column.
  `--list-expansions` lists macro expansions line by line, which ca65
  can't. No line is listed for the end of a file.
- Line information goes into the object file only with `-g`.
- ca69's object files and libraries are its own: ld65 can't read
  them, and ld69 can't read ca65's.
