# Instructions and operands

ca69 assembles every instruction of the Motorola 6809 and, with
`.setcpu "6309"` or `--cpu 6309`, every instruction of the Hitachi
6309. Mnemonics and operands are written as in Motorola's and
Hitachi's datasheets, which are the reference for what each
instruction does. This chapter is about how operands are written, and
how ca69 chooses an operand's size where the CPU has more than one.

## Addressing modes

| Mode | Written | Example |
|---|---|---|
| Inherent | the mnemonic alone | `clra`, `rts` |
| Immediate | `#` and a value | `lda #$20`, `ldx #table` |
| Direct or extended | an address | `lda count`, `jsr $F000` |
| Indexed | an offset, `,` and a register | `lda 4,x`, `stb ,u+` |
| Indirect | an indexed operand or address in `[` `]` | `lda [2,y]`, `jmp [$FFFE]` |
| Relative | the target's address | `bne loop`, `lbsr print` |
| Register list | registers, separated by commas | `pshs a,b,x` |
| Register pair | two registers | `tfr x,y`, `exg a,b` |

An instruction that takes no operand can't be given one.

### Immediate

`#` and a value. An 8-bit immediate (`lda`, `andcc`) may be from -128
to 255, and a 16-bit one (`ldx`, `addd`) from -32768 to 65535: a
negative value is written in two's complement, and anything outside
the range is an error, not cut down. Write `.lobyte(value)` or
`.loword(value)` (or `& $FF`) where only part of a value is wanted.
The 6309's `ldq #` takes 32 bits.

### Direct and extended

An address alone is a memory operand: direct addressing (one byte,
the low byte of the address, with the high byte in the DP register),
or extended addressing (two bytes, the whole address). ca69 chooses
between them; "Operand sizes", below, says how, and how to choose for
yourself.

An address may be from -32768 to 65535, like a 16-bit immediate, so
`$FFFE` and `-2` are the same address.

### Indexed

| Form | Offset |
|---|---|
| `,R` | none |
| `n,R` | the constant or link-time value `n`, from -32768 to 65535 |
| `A,R`  `B,R`  `D,R` | the accumulator, added to R |
| `,R+`  `,R++` | none, and R is increased by 1 or 2 afterwards |
| `,-R`  `,--R` | none, after R is decreased by 1 or 2 |
| `n,PCR` | the distance to the address `n`, from the end of the instruction |
| `n,PC` | `n` itself, from the end of the instruction |

R is `X`, `Y`, `U` or `S`. A name followed by a comma is always the
accumulator in `A,R`, `B,R` and `D,R`, never a symbol. `n,PCR` is how
position-independent code reaches its own data:

```ca69
        leax    message,pcr      ; X = message's address, wherever the code runs
```

Every indexed form but `,R+` and `,-R` can be made indirect by
writing it in `[` `]`: the operand's address is then read from the
address the indexed form gives. `[n]` alone is extended indirect: the
address is read from `n`. The datasheets' table of legal forms
applies, so there is no `[,R+]` or `[,-R]` (only `[,R++]` and
`[,--R]`), and an offset can't come with auto-increment or decrement.

On the 6309, `E,R`, `F,R` and `W,R` are offsets by those
accumulators, and W can be the index register too, in `,W`, `n,W`
(always a 16-bit offset), `,W++`, `,--W` and their indirect forms.

### Relative

A branch's operand is the address to branch to; ca69 works out the
offset, from the end of the instruction. The short branches (`bra`,
`bne`, `bsr`, ...) reach from -128 to 127 bytes, and a target further
away is an error. The long branches (`lbra`, `lbne`, `lbsr`, ...)
reach anywhere. ca69 never turns one into the other: they are separate
instructions.

### Register lists

`pshs`, `puls`, `pshu` and `pulu` take a list of registers, in any
order: `CC`, `A`, `B`, `D`, `DP`, `X`, `Y`, `U` or `S`, and `PC`. The
CPU pushes and pulls them in its own fixed order, whatever the order
written. A stack's own pointer can't be in its list (`pshs s` is an
error). A register given twice, or `A` or `B` with `D`, is a warning.
The list can also be given as its byte: `pshs #$16`.

### Register pairs

`tfr` and `exg`, and the 6309's register arithmetic (`addr`, `adcr`,
`subr`, `sbcr`, `andr`, `orr`, `eorr`, `cmpr`), take two registers:
`D`, `X`, `Y`, `U`, `S`, `PC`, `A`, `B`, `CC` and `DP`, and on the
6309 `W`, `V`, `E`, `F` and `0`, the zero register. Registers of
different sizes are accepted: the programming reference says what the
6809 and the 6309 do with them, which isn't the same.

### The 6309's other operands

- `tfm` copies a block, with `D`, `X`, `Y`, `U` or `S` as the pointers,
  in its four forms: `tfm x+,y+`, `tfm x-,y-`, `tfm x+,y` and `tfm x,y+`.
- `aim`, `oim`, `eim` and `tim` take an immediate value and a memory
  operand, separated by a comma: `aim #$3F,4,u`. The programming
  reference writes `;` there, which starts a comment in ca69.
- The bit operations (`band`, `biand`, `bor`, `bior`, `beor`, `bieor`,
  `ldbt`, `stbt`) take a register (`CC`, `A` or `B`), the source and
  destination bit numbers (constants from 0 to 7), and a direct
  address: `band a,1,2,$10`.
- `ldmd` and `bitmd` take an immediate byte. `ldq` and `stq` move 32
  bits, through D and W.

## Operand sizes

Three kinds of operand come in more than one size, and ca69 chooses
the size unless told:

- a memory operand: direct (one byte) or extended (two);
- an indexed offset: none, 5 bits (in the postbyte), 8 bits or 16 bits;
- a `n,PCR` offset: 8 or 16 bits.

### How ca69 chooses

ca69 uses the smallest size that fits the value:

- A memory operand whose address is a constant is direct if the
  address is in the direct page (see "The direct page", below), and
  extended otherwise. An address known only when the program is linked
  is extended, unless it has the direct address size: a label in a
  direct segment, or a name imported with `.importdp`.
- An indexed offset of 0 uses the form with no offset: `0,x`, or
  `field,x` with `field` equal to 0, assembles as `,x`, which is the
  same size and a cycle faster. Other offsets use 5, 8 or 16 bits,
  the smallest that holds them. There is no 5-bit indirect offset, so
  a small indirect offset uses 8 bits. An offset known only when
  linking uses 16 bits.
- An `n,PCR` offset uses 8 bits if the distance fits in -128 to 127,
  and 16 bits otherwise.

The value may be a name defined further on in the source, or a
distance across code whose size isn't settled yet. ca69 starts each
such operand at its smallest size, lays out the code, and makes larger
any operand whose value doesn't fit, repeating until nothing changes.
So forward references get the smallest size too, without being forced
by hand:

```ca69
        leax    table,pcr        ; 8 bits if table is near, 16 if not
        ...
table:  .byte   1, 2, 3
```

Sizes only grow in this process, which keeps it short and always
correct. Now and then, an operand whose value moved back once other
code grew keeps a larger size than its final value needs. Force the
size, as below, where a byte matters.

### Choosing for yourself

These, at the start of an operand (or just inside `[`), force its size:

| Written | Gives |
|---|---|
| `<addr`  `dp:addr` | direct addressing |
| `>addr`  `ext:addr` | extended addressing |
| `<<n,R`  `b5:n,R` | a 5-bit offset |
| `<n,R`  `b8:n,R` | an 8-bit offset (also for `n,PCR`) |
| `>n,R`  `b16:n,R` | a 16-bit offset (also for `n,PCR`) |

```ca69
        lda     >$0010           ; extended, though $10 could be direct
        lda     <<0,x            ; a 5-bit offset of 0, not ,x
        leax    b16:table,pcr    ; a 16-bit offset, whatever the distance
        lda     [<4,y]           ; indirect, with an 8-bit offset
```

A forced size that the value doesn't fit is an error. Forcing direct
addressing keeps the address's low byte: `lda <$1234` assembles as
`lda $34`, direct, which is what's wanted when DP holds `$12`.

`<`, `>` and `<<` mean this only at the start of an operand. Anywhere
else, as in `lda #<value`, they are errors; use `.lobyte()` and
`.hibyte()` for a value's bytes. The prefixes (`dp:`, `ext:`, `b5:`,
`b8:`, `b16:`) mean the same, and may be written in any case. A
memory prefix on an indexed operand, or an offset prefix on a memory
operand, is an error, and so is any of these on a branch.

**`.feature lt_gt_bytes`** gives `<` and `>` another meaning instead:
the low and high byte of the value that follows, anywhere in an
expression (`lda #<message`). With it on, only the prefixes force
sizes. `.feature lt_gt_bytes -` turns it off again. Code shared with
ca65 sources may want it; code written for ca69 seldom needs it, since
`.lobyte()` and `.hibyte()` work either way.

## The direct page

Direct addressing reaches the 256 bytes of the page whose number is in
the DP register. What DP holds when the code runs is the program's
business, but ca69 needs to know it to choose between direct and
extended addressing for a constant address. So:

- Until told otherwise, ca69 assumes DP holds 0, the register's value
  after a reset: `lda $10` is direct, and `lda $1234` is extended.
- `.setdp page` says that DP holds `page` (a constant from 0 to 255)
  from there on. Constant addresses in that page are then direct, and
  others extended:

  ```ca69
          lda     #$20
          tfr     a,dp
          .setdp  $20
          lda     $2010            ; direct
          lda     $10              ; extended
  ```

- `.setdp "NAME"` says that DP holds the page of the direct segment
  `NAME`, wherever the linker puts it. Since that page isn't known
  while assembling, a constant address is then extended unless forced
  to be direct.

ca69 can't see what the code puts in DP, so `.setdp` must say it, and
there is no way back to the first assumption: after `.setdp 0`, page 0
is checked like any other.

### Direct segments

A segment declared with the direct address size holds variables to be
reached with direct addressing:

```ca69
        .segment "DPVARS": direct
count:  .res    1
flags:  .res    1
```

Every label in it has the direct address size, so `lda count` is
direct wherever the segment is placed, and the linker fills in the low
byte of its address. The linker places a direct segment anywhere, but
not across a page boundary. Another module reaches these variables by
importing them as direct (`.importdp count`), and this module exports
them with `.exportdp` or `.export`.

The program must put the segment's page in DP before using them. The
linker can define the segment's address for it (with `define = yes`
in the configuration: see
[The linker's symbols](ld69-config.md#the-linkers-symbols)):

```ca69
        .import __DPVARS_RUN__
        lda     #.hibyte(__DPVARS_RUN__)
        tfr     a,dp
        .setdp  "DPVARS"
```

### Checks

Under an explicit `.setdp`, ca69 makes sure direct addressing reaches
what it means to:

- A forced direct operand with a constant address outside the page
  given by `.setdp page` is an error.
- A direct operand whose address is known only when linking (a direct
  label, an imported name, `<label`) is checked by the linker, once it
  has placed everything: the address must be in the page `.setdp`
  named, or in the page of the segment it named.

Without `.setdp`, nothing is checked, beyond the linker's rule that a
direct segment stays within one page. That is enough for code that
sets DP to the page of its only direct segment.
