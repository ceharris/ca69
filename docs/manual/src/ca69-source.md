# The source

A ca69 source is a text file of lines. Each line holds at most one
statement, and may end in a comment:

```ca69
{{#include ../examples/ca69/print.s}}
```

A statement is one of these, any of which may have a label before it:

- an instruction: a mnemonic, and its operand if it has one (`lda ,x+`);
- a directive: a word starting with `.`, and its arguments
  (`.import acia_put`);
- a call of a macro: its name, and its arguments;
- a definition of a constant: `name = expression`.

A line may also be empty, hold only a comment, or hold only a label.
Nothing depends on the column a statement starts in: a label is known
by its colon, not by starting in the first column, and indenting the
rest is only a convention. Lines may end in a line feed, a carriage
return and line feed, or a carriage return.

## Comments

A comment starts with `;` and runs to the end of the line. With
`.feature c_comments`, `/* ... */` is a comment too, which may run over
several lines.

## Labels

A label is a name followed by a colon. It is given the address of the
statement it is on; alone on its line, it is given the address of what
comes next:

```ca69
table:  .byte   1, 2, 4, 8
start:
        ldx     #table
```

There are kinds of label besides these:

- A *cheap local* label starts with `@` (`@loop:`). It is known only
  between the two ordinary labels around it, so the same name can be
  used again further on.
- An *unnamed* label is a colon alone (`:`). It is referred to as `:+`,
  the next one, or `:-`, the one before, and `:++` or `:--` for the
  second one away, and so on.
- `::name:` defines `name` in the outermost scope. This is also how to
  give a label the name of a mnemonic, which at the start of a statement
  would be read as the instruction.

```ca69
delay:  ldb     #10
@outer: lda     #0
:       deca
        bne     :-               ; the unnamed label just above
        decb
        bne     @outer
        rts
```

The chapter [Symbols and scopes](ca69-symbols.md) says more about labels, and about
`.proc` and `.scope`, which give names their own scopes.

## Constants

```ca69
cols    = 40
rows    = 24
screen  = cols * rows
```

`name = expression` defines a constant. The expression may use names
defined further on, and it is worked out when it is first needed. A
constant can't be defined twice; for a value that changes, use `.set`
(`n .set n + 1`). `name := expression` is accepted too, and means the
same as `=`.

A constant may also be a value that is known only once the program is
linked, such as `end - start` across segments, or an imported name
plus an offset. It is then worked out each time it is used.

## Names

A name starts with a letter or `_`, followed by letters, digits and
`_`. Names are case-sensitive: `Count` and `count` are two names.
`.case -`, or the option `-i`, makes them case-insensitive. The features
`at_in_identifiers`, `dollar_in_identifiers` and
`leading_dot_in_identifiers` allow `@`, `$` or a leading `.` in names
(see [Running ca69](ca69-usage.md)).

Mnemonics, register names and directives are case-insensitive: `LDA`,
`lda` and `Lda` are the same instruction, and `.BYTE` the same
directive as `.byte`.

The mnemonics of the CPU being assembled for are reserved at the start
of a statement: there, a mnemonic is always the instruction. Anywhere
else, it is an ordinary name, and so are register names, except where
the operand needs a register (`,x`, `tfr a,b`). On the 6809, the
6309's mnemonics aren't reserved at all, so a 6809 program can name a
label `sexw` or `addr`.

## Numbers

| Form | Base | Example |
|---|---|---|
| digits | decimal | `100` |
| `$` and hex digits | hexadecimal | `$FF`, `$e000` |
| a digit, hex digits, then `h` | hexadecimal | `0FFh`, `10h` |
| `%` and binary digits | binary | `%10100101` |

Hex digits may be either case. A number has at most 32 bits. With
`.feature underline_in_numbers`, `_` may separate digits:
`%1010_0101`.

## Characters and strings

A character constant is one character in single quotes: `'A'`. Its
value is the character's code, as translated by the character map
(`.charmap`), which by default leaves every character as it is. So
`lda #'A'` loads `$41`.

A string is text in double quotes: `"Hello"`. Strings are used by
directives (`.byte "Hello", 0`, `.include "defs.inc"`) and functions
(`.strlen("Hello")`), but aren't numbers. A string can't contain its
own quote, and has no escapes unless `.feature string_escapes` is on,
which gives `\"`, `\\`, `\n` and the rest (see [Running ca69](ca69-usage.md)).

## Long lines

With `.feature line_continuations` (or `.linecont +`), a `\` at the
end of a line joins the next line to it, so a long statement can be
written over several lines:

```ca69
        .linecont +
        .byte   "A long message, ", \
                "on two lines", 0
```

## The CPU

A source is assembled for the 6809 unless the command line says
`--cpu 6309`, or the source says

```ca69
        .setcpu "6309"
```

which applies from where it is to the end of the source, or to the
next `.setcpu`. `.setcpu "6809"` switches back to the 6809, so a
source can keep 6309 code to the parts that need it. The CPU decides
which instructions and registers there are, and which mnemonics are
reserved.

## Other files

`.include "file"` reads another source file in place of the line, as
though its text were there. It is how definitions shared by several
modules (the addresses of a machine's devices, say) are usually kept:

```ca69
        .include "board.inc"
```

`.incbin "file"` puts a file's bytes into the code, as they are: a
font, say, or a table made by another program. `.incbin "file", start`
starts at byte `start` of the file, and `.incbin "file", start, size`
takes `size` bytes.

Both look for the file next to the source that names it, then in the
directories given with `-I` (for `.include`) or `--bin-include-dir`
(for `.incbin`).

`.end` ends the source: nothing after it is read.
