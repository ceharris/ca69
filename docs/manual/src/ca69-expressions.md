# Expressions

Wherever a statement takes a value (an operand, a constant's
definition, a directive's argument), it takes an expression:

```ca69
buffer  = $0400
size    = 128
        ldx     #buffer + size - 1
        lda     #.hibyte(buffer)
        .byte   (size / 8) | $80, 'A' + 1
```

## Values

A value is a 32-bit signed integer, and arithmetic wraps around at 32
bits, the same on every computer ca69 runs on: `$FFFFFFFF` is -1, and
`$7FFFFFFF + 1` is `-$80000000`. Where a value goes into the code, its
range is checked there: from -128 to 255 for a byte, and from -32768
to 65535 for a word (see [Instructions and operands](ca69-instructions.md)).

The terms of an expression are:

- numbers and character constants (see [The source](ca69-source.md));
- names of labels and constants, with their scopes (`io::acia`), and
  `@local` and unnamed (`:+`, `:-`) labels;
- `*`, the current address: the address of the statement, or in a list
  of data (`.byte`, `.word`, ...), of the item being assembled, so
  `.word *, *` gives two different addresses;
- a function's result, such as `.hibyte(addr)`;
- an expression in parentheses.

## Operators

From the highest precedence to the lowest. Operators on one line have
the same precedence, and are applied from left to right.

| Operators | |
|---|---|
| `+`  `-`  `~` `.bitnot`  `^` | unary: plus, minus, bitwise not, bank byte (bits 16 to 23) |
| `*`  `/`  `.mod`  `&` `.bitand`  `^` `.bitxor`  `<<` `.shl`  `>>` `.shr` | multiply, divide, remainder, bitwise and, bitwise exclusive or, shift left, shift right |
| `+`  `-`  <code>&#124;</code> `.bitor` | add, subtract, bitwise or |
| `=`  `<>`  `<`  `>`  `<=`  `>=` | equal, not equal, less, greater, less or equal, greater or equal |
| `&&` `.and`  `.xor` | logical and, logical exclusive or |
| <code>&#124;&#124;</code> `.or` | logical or |
| `!` `.not` | logical not |

- `/` and `.mod` round toward zero, so `-7 / 2` is -3 and `-7 .mod 2`
  is -1. Dividing by zero is an error.
- `<<` and `>>` shift by the right operand's bits; a negative count
  shifts the other way, and a count of 32 or more gives 0 (or -1, for
  `>>` of a negative value, which keeps the sign).
- Comparisons compare signed values, and give 1 for true and 0 for
  false.
- The logical operators take any value but 0 as true, and give 1 or 0.
  `.xor` is true when exactly one side is.
- `!` has the lowest precedence of all, so it can only
  start an expression or a parenthesized part of one: `a && !b` is an
  error, and is written `a && (!b)`.
- `=` compares. It defines a constant only as the first thing after a
  name at the start of a statement.

The words (`.mod`, `.and`, `.shl`, ...) may be written in any case.

`<` and `>` before a value are not operators: at the start of an
operand they force its size, and elsewhere they are errors (see
[Instructions and operands](ca69-instructions.md)). With `.feature lt_gt_bytes`, they give
the low and high byte of the value.

## Functions

These functions give values. Their names may be written in any case.

| Function | Value |
|---|---|
| `.lobyte(v)` | bits 0 to 7 of `v` |
| `.hibyte(v)` | bits 8 to 15 |
| `.bankbyte(v)` | bits 16 to 23 |
| `.loword(v)` | bits 0 to 15 |
| `.hiword(v)` | bits 16 to 31 |
| `.min(a, b)`, `.max(a, b)` | the smaller or the larger of two values |
| `.strlen(s)` | the length of the string `s` |
| `.strat(s, i)` | the code of the character at index `i` of `s`, counting from 0, through the character map |
| `.const(v)` | 1 if `v` is a constant known at that point, 0 if not (an address in a relocatable segment isn't) |
| `.defined(name)` | 1 if `name` is defined at that point, as a label or constant (not an import), 0 if not; also `.def` |
| `.referenced(name)` | 1 if `name` has been used so far, in an expression or by exporting it, 0 if not; also `.ref` |
| `.addrsize(name)` | 1 if `name` has the direct address size, 2 if absolute, 0 if not known |
| `.sizeof(name)` | the size in bytes of a structure, union, member, scope, `.proc`, or a label reserved with `.tag` |
| `.definedmacro(name)` | 1 if `name` is a macro, 0 if not |
| `.ismnemonic(word)` | 1 if `word` is an instruction of the current CPU, 0 if not; also `.ismnem` |
| `.blank(tokens)` | 1 if the tokens are none at all, 0 if not |
| `.tcount(tokens)` | the number of tokens |
| `.match(a, b)` | 1 if the token lists `a` and `b` are alike: the same kinds of token |
| `.xmatch(a, b)` | 1 if they are the same tokens |
| `.paramcount` | in a macro, the number of arguments it was called with |
| `.time` | the time of assembly, in seconds since the start of 1970 |
| `.version` | ca69's version, as major × $100 + minor: `$0101` for 1.1 |

The chapters [Symbols and scopes](ca69-symbols.md), [Macros and .repeat](ca69-macros.md), [Structures,
unions and enums](ca69-structures.md) and [Text and tokens](ca69-text.md) say more about the functions
they cover. Other functions, such as `.concat` and `.sprintf`, make
names and strings rather than values; they are in [Text and tokens](ca69-text.md).

## Values known when linking

Many values aren't known until the program is linked: the address of a
label in a relocatable segment, an imported name, or anything made
from them. ca69 works out what it can, and leaves the rest of the
expression for the linker, which works it out once everything is
placed. Any operator, and functions such as `.hibyte`, may be used on
such a value:

```ca69
        .import handler
        ldd     #handler + 3
        lda     #.hibyte(handler)
        .word   table_end - table   ; known now if both are in one segment
```

Some differences of addresses are known while assembling: those of two
labels in the same segment, a branch's distance to a label in its own
segment, and `n,PCR` to one. Others, such as the distance between
labels in two segments, are left for the linker.

A few places need a value while the source is being read, because it
decides what is assembled: `.if`, the count of `.res`, `.org`'s
address, `.setdp`'s page, a bit number, and the like. A value there
must be a constant known at that point: a number, or names already
defined as constants. A label further on, or a size not yet settled,
won't do:

```ca69
        .res    end - start      ; an error: start and end come later
start:  nop
end:
```
