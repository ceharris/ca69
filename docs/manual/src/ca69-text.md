# Text and tokens

ca69 reads a source as *tokens*: names, numbers, strings, operators
and punctuation. Some of its features work on the tokens themselves
rather than on values: `.define` replaces a name with other tokens,
and the token functions make new names and strings from old ones. The
character map decides which bytes a string's characters become.

## .define

```ca69
        .define VERSION 3
        .define TWICE(v) ((v) * 2)

        .byte   VERSION, TWICE 4         ; 3, 8
```

`.define name tokens` makes `name` stand for the rest of the line.
Wherever the name appears after that, it is replaced by those tokens,
before anything else reads them, so a define can stand for anything:
part of an expression, a mnemonic, a directive.

With parameters in parentheses straight after the name, a define takes
arguments, written after its name **without** parentheses and
separated by commas. The last argument runs to the end of the line, so
`TWICE(3)+1` passes `(3)+1` and gives `((3)+1 * 2)`, 5; write
`TWICE {3}+1` for 7. An argument in braces ends at the closing brace,
and the braces aren't part of it. Every parameter needs an argument.

`.undefine name` (or `.undef`) removes a define, after which it can be
defined again. Defines share their names with macros, and are
case-sensitive. A macro or `.repeat` body keeps the tokens a define
had when the body was stored.

## Token functions

These are replaced by what they make as ca69 reads them, so they can
be used wherever a name or string could be written:

| Function | Makes |
|---|---|
| `.concat(s, ...)` | one string of the strings given: `.concat("ab", "cd")` is `"abcd"` |
| `.string(x)` | a string of `x`: a name as written (`"msg"`), or the value of a constant expression in decimal |
| `.ident(s)` | a name of the string `s`: `.ident("label")` is `label` |
| `.sprintf(format, ...)` | a string, formatted as C's `printf` does |
| `.left(n, tokens)` | the first `n` tokens |
| `.right(n, tokens)` | the last `n` tokens |
| `.mid(start, n, tokens)` | `n` tokens from `start`, counting from 0 |

```ca69
        .byte   .sprintf("v%d.%02d", 1, 5)       ; "v1.05"
        .ident(.concat("lab", "el")): .byte 7    ; defines label
```

`.sprintf` takes `%d`, `%i`, `%o`, `%u`, `%x` and `%X` for numbers,
`%s` for strings and `%c` for characters, with C's flags, widths and
precisions, on 32-bit values.

The token lists of `.left`, `.right` and `.mid` may be in braces, so
that they can hold commas. Commas count as tokens: `.left(3, {1, 2,
3})` is `1, 2`.

These functions on tokens give values:

| Function | Value |
|---|---|
| `.tcount(tokens)` | the number of tokens |
| `.match(a, b)` | 1 if the token lists are alike: the same kinds of token, in order (`.match(1 2, 3 4)` is 1) |
| `.xmatch(a, b)` | 1 if they are the same tokens |
| `.strat(s, i)` | the code of character `i` of the string `s`, from 0 |
| `.strlen(s)` | the length of the string `s` |
| `.ismnemonic(name)` | 1 if `name` is an instruction of the current CPU |

They are mostly for macros, to look at the arguments they were given:

```ca69
        .macro  load reg, value
        .if     .xmatch(reg, a)
        lda     value
        .elseif .xmatch(reg, b)
        ldb     value
        .else
        .error  "load takes a or b"
        .endif
        .endmacro
```

## The character map

Characters in strings and character constants become bytes through
the *character map*, which at first leaves every character as it is.
`.charmap char, byte` changes it for one character, for a machine
whose character set isn't ASCII:

```ca69
        .charmap 'A', $C1
        .byte   "AB", 'A'                ; $C1, $42, $C1
```

The map applies to strings in `.byte` and `.asciiz`, to character
constants anywhere in expressions, and to `.strat`. It doesn't apply
to `.literal "text"`, which puts a string's characters as they are,
nor to the text of `.out`, `.error` and the like.
`.pushcharmap` saves the map and `.popcharmap` restores it, so an
included file can change it for its own strings.

## How names are read

| Directive | |
|---|---|
| `.case -` | Make names case-insensitive from here, as `-i` does; `.case +` makes them case-sensitive again. |
| `.localchar '?'` | Start cheap locals with `?` instead of `@`; `.localchar '@'` goes back. These are the only two characters it takes. |
| `.linecont +` | Let a `\` at the end of a line join the next line to it; `.linecont -` stops it. |
| `.feature name [+ \| -]` | Turn on or off one of the features in [Running ca69](ca69-usage.md#how-the-source-is-read). |

Each takes effect from the next line.
