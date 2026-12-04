# Directives

This chapter lists every word starting with `.` that ca69 knows, in
four sections: the directives, which are statements; the functions,
which are used in expressions; the operators written as words; and the
words of ca65 that ca69 doesn't support, with what to use instead.
Each section is in alphabetical order, and a directive's other names
are given with it (`.byte`, `.byt`). All of them may be written in any
case.

In the forms below, `[...]` is optional, `...` means more of the same,
separated by commas, and `|` separates choices. A *constant* must be
known on the line: a number, or names already defined as constants.
Where a directive takes `on` or `off`, it also takes `+` for `on` and
`-` for `off`, and nothing at all means `on`.

## Directives

### `.align`

`.align n[, fill]`

Pads with uninitialized bytes, or with `fill`, up to the next address
that is a multiple of `n`, a constant power of two from 1 to `$10000`.
Outside `.org`, it also makes the linker start the segment at a
multiple of `n`. See [Segments](ca69-segments.md#reserving-space).

### `.asciiz`

`.asciiz string, ...`

Puts the strings' characters, through the character map, then one
zero byte after the last: `.asciiz "ab", "c"` is `61 62 63 00`.

### `.assert`

`.assert expr, action[, "message"]`

Checks that `expr` isn't 0. The action is `error`, `warning` (checked
by ca69 if the value is known while assembling, and by the linker
otherwise), `lderror` or `ldwarning` (always checked by the linker).
See [Conditional assembly](ca69-conditionals.md#assertions).

### `.bss`

Makes `BSS` the current segment, as `.segment "BSS"` does.

### `.byte`, `.byt`

`.byte value|string, ...`

Puts a byte for each value, from -128 to 255, and the characters of
each string, through the character map. A value known only when
linking is filled in by the linker.

### `.case`

`.case on|off`

Makes names case-sensitive (`on`, the default) or not (`off`), from
the next line, as `-i` does from the start. With `off`, names are read
in upper case.

### `.charmap`

`.charmap char, byte`

From here on, the character `char` becomes `byte` in strings and
character constants. Both are constants from 0 to 255. See
[Text and tokens](ca69-text.md#the-character-map).

### `.code`

Makes `CODE` the current segment, as `.segment "CODE"` does. `CODE`
is also the segment a source starts in.

### `.data`

Makes `DATA` the current segment, as `.segment "DATA"` does.

### `.debuginfo`

`.debuginfo on|off`

Writes debug information to the object file, as `-g` does, or not.
The last `.debuginfo` in the source decides, whatever the command
line says. See [Listings and debug information](ca69-listings.md#debug-information).

### `.define`

`.define name[(param, ...)] tokens`

Makes `name` stand for the rest of the line, wherever it appears
after this. With parameters, a use takes arguments, without
parentheses. See [Text and tokens](ca69-text.md#define).

### `.delmacro`, `.delmac`

`.delmacro name`

Deletes the macro `name`, which can't be one being expanded.

### `.dword`

`.dword value, ...`

Puts each value as 32 bits, high byte first.

### `.end`

Ends the source: nothing after this line is read, including the rest
of any files that included this one. The rest of the line is ignored.

### `.enum`, `.endenum`

`.enum [name]` ... `.endenum`

Defines constants: each member is `name [= value]`, and a member
without a value is 1 more than the one before (0 for the first). With
a name, the members are in its scope (`name::member`). See
[Structures, unions and enums](ca69-structures.md#enums).

### `.error`

`.error "message"`

Reports an error with the message, at this line. No object file is
written.

### `.exitmacro`, `.exitmac`

In a macro's body, ends its expansion at once, along with any
`.repeat` and conditionals it is in.

### `.export`

`.export name[: size][ = value], ...`

Makes each name known to other modules. With `= value`, it also
defines the name as a constant. `size` is `direct` or `absolute`. See
[Symbols and scopes](ca69-symbols.md#modules).

### `.exportdp`

`.exportdp name[ = value], ...`

As `.export`, with the direct address size.

### `.fatal`

`.fatal "message"`

Reports an error with the message, and stops assembling.

### `.feature`

`.feature name [on|off], ...`

Turns features on or off, from the next line. The features are listed
in [Running ca69](ca69-usage.md#how-the-source-is-read).

### `.forceimport`

`.forceimport name[: size], ...`

As `.import`, but the import is written to the object file even if
nothing uses the name, so that the linker links what defines it.

### `.global`

`.global name[: size][ = value], ...`

Exports each name if this module defines it, and imports it if not.
With `= value`, it defines and exports the name.

### `.globaldp`

`.globaldp name[ = value], ...`

As `.global`, with the direct address size.

### `.hibytes`

`.hibytes value, ...`

Puts bits 8 to 15 of each value, a byte each.

### `.if`, `.elseif`, `.else`, `.endif`

`.if expr` ... [`.elseif expr` ...] ... [`.else` ...] `.endif`

Assembles the lines of the first branch whose `expr` isn't 0, or of
the `.else` branch if none is. Each `expr` must be a constant. See
[Conditional assembly](ca69-conditionals.md).

### `.ifblank`

`.ifblank tokens`

As `.if`, true if there are no tokens: for a macro's parameter.

### `.ifconst`

`.ifconst expr`

As `.if`, true if `expr` is a constant known at this point.

### `.ifdef`

`.ifdef name`

As `.if`, true if `name` is defined at this point, as a label or
constant (not an import).

### `.ifnblank`

`.ifnblank tokens`

As `.if`, true if there are tokens.

### `.ifnconst`

`.ifnconst expr`

As `.if`, true if `expr` isn't a constant known at this point.

### `.ifndef`

`.ifndef name`

As `.if`, true if `name` isn't defined at this point.

### `.ifnref`

`.ifnref name`

As `.if`, true if `name` hasn't been used so far.

### `.ifref`

`.ifref name`

As `.if`, true if `name` has been used so far, in an expression or by
exporting it.

### `.import`

`.import name[: size], ...`

Declares names that another module defines and exports. `size` is
`direct` or `absolute`, the default.

### `.importdp`

`.importdp name[: size], ...`

As `.import`, with the direct address size unless a name says
otherwise.

### `.incbin`

`.incbin "file"[, start[, size]]`

Puts the file's bytes, from byte `start` (0 by default) for `size`
bytes (to its end by default); both are constants. The file is looked
for next to the files being read, then in the `--bin-include-dir`
directories.

### `.include`

`.include "file"`

Reads the file's lines here. The file is looked for next to the files
being read, then in the `-I` directories. Includes nest at most 32
deep.

### `.linecont`

`.linecont on|off`

Lets a `\` at the end of a line join the next line to it, or not:
the feature `line_continuations`.

### `.list`

`.list on|off`

Starts or stops listing lines (with `-l`). They nest: `.list off`
twice needs `.list on` twice.

### `.listbytes`

`.listbytes n|unlimited`

Lists at most `n` bytes (4 to 255) for a line, from here on, as
`--list-bytes` does.

### `.literal`

`.literal value|string, ...`

As `.byte`, but strings are put as they are, not through the
character map.

### `.lobytes`

`.lobytes value, ...`

Puts bits 0 to 7 of each value, a byte each.

### `.local`

`.local name, ...`

In a macro's body, makes each name new at each expansion. See
[Macros and .repeat](ca69-macros.md#labels-in-a-macro).

### `.localchar`

`.localchar '@'|'?'`

The character that starts cheap locals from the next line: `@`, the
default, or `?`.

### `.macro`, `.mac`, `.endmacro`, `.endmac`

`.macro name [param, ...]` ... `.endmacro`

Defines a macro. See [Macros and .repeat](ca69-macros.md).

### `.org`

`.org address`

Assembles what follows for `address`, a constant from 0 to `$FFFF`,
in the current segment, until `.reloc`. Labels there are constants.
Inside a `.struct` or `.union`, sets the next member's offset. See
[Segments](ca69-segments.md#code-at-a-fixed-address).

### `.out`

`.out "message"`

Prints the message while assembling.

### `.pagelength`, `.pagelen`

`.pagelength n|unlimited`

Splits the listing into pages of `n` lines (32 to 127), or not, as
`--pagelength` does. The last one in the source decides.

### `.proc`, `.endproc`

`.proc name` ... `.endproc`

Defines the label `name` and opens a scope of that name, which also
starts a new set of cheap locals. See
[Symbols and scopes](ca69-symbols.md#scopes).

### `.pushcharmap`, `.popcharmap`

Saves the character map, and restores the one saved last. They nest
16 deep.

### `.pushcpu`, `.popcpu`

Saves the CPU that `.setcpu` chose, and restores the one saved last.
They nest 8 deep.

### `.pushseg`, `.popseg`

Saves the current segment, and makes the one saved last current
again, where it had got to. They nest 16 deep.

### `.referto`, `.refto`

`.referto name`

Counts `name` as used, for `.referenced` and `.ifref`, without using
it. A name never defined is an error.

### `.reloc`

Ends an `.org` region: what follows has relocatable addresses again,
continuing after the region's bytes.

### `.repeat`, `.endrepeat`, `.endrep`

`.repeat count[, name]` ... `.endrepeat`

Assembles the lines `count` times, a constant of 0 or more. `name` in
them is the number of the pass, from 0. See
[Macros and .repeat](ca69-macros.md#repeat).

### `.res`

`.res count[, fill]`

Reserves `count` bytes, a constant from 0 to 65536: uninitialized, or
each `fill`.

### `.rodata`

Makes `RODATA` the current segment, as `.segment "RODATA"` does.

### `.scope`, `.endscope`

`.scope [name]` ... `.endscope`

Opens a scope, with a name or without. See
[Symbols and scopes](ca69-symbols.md#scopes).

### `.segment`

`.segment "NAME"[: direct|absolute]`

Makes `NAME` the current segment. The address size, `direct` (or
`dp`) or `absolute` (or `abs`), can be given the first time. See
[Segments](ca69-segments.md).

### `.set`

`name .set value`

Defines a variable, or gives it a new value: a constant. See
[Symbols and scopes](ca69-symbols.md#variables).

### `.setcpu`

`.setcpu "6809"|"6309"`

Assembles for that CPU from here on.

### `.setdp`

`.setdp page` or `.setdp "NAME"`

Says that the DP register holds `page`, a constant from 0 to 255, or
the page of the direct segment `NAME`, from here on. See
[The direct page](ca69-instructions.md#the-direct-page).

### `.struct`, `.endstruct`

`.struct [name]` ... `.endstruct`

Defines a structure: its members are constants, their offsets. See
[Structures, unions and enums](ca69-structures.md).

### `.tag`

`.tag name[, count]`

Reserves the size of the structure or union `name`, `count` times (1
by default), uninitialized. In a structure, a member of that type.

### `.undefine`, `.undef`

`.undefine name`

Removes a `.define`.

### `.union`, `.endunion`

`.union [name]` ... `.endunion`

Defines a union: as a structure, but every member starts at 0.

### `.warning`

`.warning "message"`

Reports a warning with the message, at this line.

### `.word`, `.addr`, `.dbyt`

`.word value, ...`

Puts each value, from -32768 to 65535, as 16 bits, high byte first,
as the 6809 reads them.

## Functions

These are used in expressions. Those that make names, strings or
tokens can be used wherever those could be written.

### `.addrsize`

`.addrsize(name)` is 1 if `name` has the direct address size, 2 if
absolute, and 0 if that isn't known yet, with a warning. A name not
seen before is an error.

### `.bankbyte`

`.bankbyte(v)` is bits 16 to 23 of `v`, as unary `^` is.

### `.blank`

`.blank(tokens)` is 1 if there are no tokens, 0 if there are.

### `.concat`

`.concat(string, ...)` is one string of the strings given.

### `.const`

`.const(expr)` is 1 if `expr` is a constant known at this point, 0 if
not.

### `.defined`, `.def`

`.defined(name)` is 1 if `name` is defined at this point, as a label
or constant (not an import), 0 if not.

### `.definedmacro`

`.definedmacro(name)` is 1 if `name` is a macro, 0 if not.

### `.hibyte`

`.hibyte(v)` is bits 8 to 15 of `v`.

### `.hiword`

`.hiword(v)` is bits 16 to 31 of `v`.

### `.ident`

`.ident(string)` is the name the string spells.

### `.ismnemonic`, `.ismnem`

`.ismnemonic(name)` is 1 if `name` is an instruction of the current
CPU, 0 if not.

### `.left`

`.left(n, tokens)` is the first `n` tokens.

### `.lobyte`

`.lobyte(v)` is bits 0 to 7 of `v`.

### `.loword`

`.loword(v)` is bits 0 to 15 of `v`.

### `.match`

`.match(tokens, tokens)` is 1 if the two lists have the same kinds of
token, in order, 0 if not.

### `.max`

`.max(a, b)` is the larger of two values.

### `.mid`

`.mid(start, n, tokens)` is `n` tokens from `start`, counting from 0.

### `.min`

`.min(a, b)` is the smaller of two values.

### `.paramcount`

In a macro's body, the number of arguments it was called with, empty
ones included.

### `.referenced`, `.ref`

`.referenced(name)` is 1 if `name` has been used so far, in an
expression or by exporting it, 0 if not.

### `.right`

`.right(n, tokens)` is the last `n` tokens.

### `.sizeof`

`.sizeof(name)` is the size in bytes of a structure, union, member,
scope or `.proc`, or of a label: the bytes its line made, or for a
label on `.tag`, the structure's size.

### `.sprintf`

`.sprintf(format, value, ...)` is a string, formatted as C's `printf`
does, with `%d`, `%i`, `%o`, `%u`, `%x`, `%X`, `%s` and `%c`.

### `.strat`

`.strat(string, i)` is the code of the character at index `i` of the
string, from 0, through the character map.

### `.string`

`.string(x)` is a string: the name `x` as written, or the value of a
constant expression in decimal.

### `.strlen`

`.strlen(string)` is the string's length.

### `.tcount`

`.tcount(tokens)` is the number of tokens.

### `.time`

The time of assembly, in seconds since the start of 1970.

### `.version`

ca69's version, as major × $100 + minor: `$0101` for 1.1.

### `.xmatch`

`.xmatch(tokens, tokens)` is 1 if the two lists are the same tokens,
0 if not.

## Operators

These are other names of operators (see
[Expressions](ca69-expressions.md#operators)).

| Word | Same as | |
|---|---|---|
| `.and` | `&&` | logical and |
| `.bitand` | `&` | bitwise and |
| `.bitnot` | `~` | bitwise not |
| `.bitor` | <code>&#124;</code> | bitwise or |
| `.bitxor` | `^` | bitwise exclusive or |
| `.mod` | | remainder |
| `.not` | `!` | logical not |
| `.or` | <code>&#124;&#124;</code> | logical or |
| `.shl` | `<<` | shift left |
| `.shr` | `>>` | shift right |
| `.xor` | | logical exclusive or |

## Not supported

These are ca65's, and are errors in ca69, mostly because they are for
the 6502 and the 65816. They are reserved all the same, so that
`.feature leading_dot_in_identifiers` can't make names of them.

| Word | In ca65 | In ca69 |
|---|---|---|
| `.a8`, `.a16`, `.i8`, `.i16` | the 65816's register sizes | none |
| `.asize`, `.isize` | the 65816's register sizes, as values | none |
| `.autoimport` | imports every name not defined | `.import` the names |
| `.bank` | the bank attribute of a memory area | none |
| `.bankbytes` | bits 16 to 23 of each value, as data | `.byte .bankbyte(v), ...` |
| `.condes` | a routine for a table the linker gathers | none |
| `.constructor` | a routine run at startup, through such a table | none |
| `.cpu` | the CPU's instruction sets, as bits | `.ismnemonic` |
| `.dbg` | a compiler's debug information | `-g` |
| `.destructor` | a routine run at exit, through such a table | none |
| `.exportzp` | exports on the zero page | `.exportdp` |
| `.faraddr` | 24-bit addresses, as data | none |
| `.fileopt`, `.fopt` | comments in the object file | none |
| `.forceword` | absolute addressing for a name | `>` or `ext:` on the operand |
| `.globalzp` | globals on the zero page | `.globaldp` |
| `.ifp02`, `.ifp4510`, `.ifp816`, `.ifpc02`, `.ifpdtv`, `.ifpsc02` | tests of the 6502 CPU chosen | `.if .ismnemonic(...)` |
| `.importzp` | imports on the zero page | `.importdp` |
| `.interruptor` | an interrupt routine, through such a table | none |
| `.macpack` | packages of 6502 macros | none |
| `.null` | a reserved word | none |
| `.p02`, `.p4510`, `.p816`, `.pc02`, `.pdtv`, `.psc02` | the 6502 CPU to assemble for | `.setcpu` |
| `.smart` | guesses at the 65816's register sizes | none |
| `.zeropage` | the `ZEROPAGE` segment | `.segment "ZEROPAGE": direct` |
