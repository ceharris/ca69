# Running ca69

```
ca69 [options] file
```

`ca69` assembles one source file into one object file. Unless `-o`
says otherwise, the object file has the source's name with its
extension replaced by `.o`, in the same directory:

```
ca69 serial.s                  # writes serial.o
ca69 -o build/serial.o serial.s
ca69 --cpu 6309 -l main.lst main.s
```

The object file holds the source's code and data by segment, the
symbols it exports and imports, and what the linker must fill in. It
is linked with [`ld69`](ld69-usage.md), or put into a library with [`ar69`](ar69.md).

## Messages

Problems are reported with the file, line and column where they are,
in the form compilers use, which editors can take you to:

```
serial.s:14:9: error: value 300 doesn't fit in 8 bits (-128 to 255)
serial.s:20:18: warning: 'a' is already in the register list
```

An *error* means the source can't be assembled as written. `ca69` goes
on reading, to report as many errors as it can, but writes no object
file, and exits with status 1. An object file left by an earlier run
stays as it was. A *warning* is about something that assembles but is
probably a mistake; the object file is still written. A *note*, after
an error or warning, says more about it: where something was defined
first, say, or which macro call a line came from.

## Options

Options and the source file may be given in any order. An option that
takes a value takes it as the next word (`-o file.o`); `-D` also takes
it in the same word (`-DDEBUG`).

### Output

| Option | |
|---|---|
| `-o FILE` | Write the object file to `FILE`. |
| `-A`, `--absolute` | Make each `.org` start a block of its own, which the linker places at the `.org`'s address, and allow no segments: see [Blocks placed by `.org`](ca69-segments.md#blocks-placed-by-org--a). |

### The CPU

| Option | |
|---|---|
| `--cpu CPU` | Assemble for `CPU`: `6809`, the default, or `6309`. |

On the 6809, the 6309's instructions and registers are errors. A
source can also choose its CPU with `.setcpu "6309"` (see
[Instructions and operands](ca69-instructions.md)), which takes effect from where it is.

### Symbols

| Option | |
|---|---|
| `-D NAME[=VALUE]` | Define the constant `NAME` before the first line, as `NAME = VALUE` would. `VALUE` is decimal, `$` hex or `0x` hex, with a `-` before it if negative; without it, the value is 0. With `--dialect a09`, it is the value a09's `-D` would give, which decides the source's `if`s. With `--dialect asmb`, `NAME` is `A`, `B` or `C`, and `VALUE` is the text of ASMB's command-line parameter `&A`, `&B` or `&C`, empty if not given. |

`-D` lets one source be assembled in different ways, with `.ifdef` or
`.if` testing the name:

```
ca69 -D DEBUG monitor.s
ca69 -D 'BAUD=$0F' -D ROMSIZE=8192 monitor.s
```

Quote a value with a `$` in it, as above, or the shell takes the `$`
as its own. Defining the same name in the source as well is an error.
`-D` names keep their case even with `-i`, so with `-i` they can't be
used.

### How the source is read

| Option | |
|---|---|
| `--feature NAME` | Turn on the feature `NAME` from the start, as `.feature NAME` in the first line would. May be given more than once. |
| `-i`, `--ignore-case` | Make names case-insensitive, as `.case -` would. |

The features change how ca69 reads its source. All
are off unless turned on, here or with `.feature` in the source, which
can also turn one off again (`.feature c_comments -`). Their names may
be written in any case.

| Feature | |
|---|---|
| `lt_gt_bytes` | `<` and `>` before a value give its low and high byte, rather than forcing an operand's size (see [Instructions and operands](ca69-instructions.md)). |
| `string_escapes` | In strings, `\` starts an escape: `\\`, `\'`, `\"`, `\t`, `\r`, `\n`, and `\xNN` for the character with the hex code `NN`. |
| `c_comments` | `/* ... */` is a comment, which may run over several lines. Comments don't nest. |
| `line_continuations` | A `\` at the end of a line joins the next line to it. Also `.linecont +`. |
| `underline_in_numbers` | `_` may come between the digits of a number, as in `%1010_0101` or `$FF_FF`. |
| `loose_string_term` | Strings may be written in `'` as well as `"`. One character in `'` is still a character constant. |
| `loose_char_term` | Character constants may be written in `"` as well as `'`. |
| `missing_char_term` | A character constant may leave out its closing quote: `'a`. This doesn't work together with `loose_string_term`. |
| `at_in_identifiers` | `@` may be part of a name, after its first character. |
| `dollar_in_identifiers` | `$` may be part of a name, after its first character. |
| `leading_dot_in_identifiers` | A name may start with `.`, if it isn't the name of a directive or function. |
| `org_per_seg` | Accepted, for ca65's sources, and always on: in ca69, `.org` applies to the segment it is in. It can't be turned off. |
| `addrsize` | Accepted, for ca65's sources, and does nothing, with a warning: `.addrsize` always works. |

With `-i`, names are changed to upper case as they are read, so they
are upper case in the object file too, and in what the
linker writes: `.export count` exports `COUNT`. Directives, mnemonics
and register names are case-insensitive anyway.

### Finding files

| Option | |
|---|---|
| `-I DIR`, `--include-dir DIR` | Look for the files of `.include` in `DIR` too. |
| `--bin-include-dir DIR` | Look for the files of `.incbin` in `DIR` too. |

A file named by `.include` or `.incbin` is looked for first in the
directory of the file being read, then in the directories of the files
that included it, and then in each directory given for it, in order.
Both options may be given more than once.

### Listings

| Option | |
|---|---|
| `-l FILE`, `--listing FILE` | Write a listing to `FILE`: each line of the source, with its address and the bytes it made. |
| `--list-bytes N` | Show at most `N` bytes for a line of the listing, from 4 to 255, or 0 for all of them. The default is 12. |
| `--list-expansions` | List the lines of macro expansions too, not only the lines that call the macros. |
| `--pagelength N` | Split the listing into pages of `N` lines, from 32 to 127, each starting with a form feed and the listing's header. `-1`, the default, makes no pages. `.pagelength` in the source wins. |

The chapter [Listings and debug information](ca69-listings.md) describes the listing.

### Debug information

| Option | |
|---|---|
| `-g`, `--debug-info` | Put debug information into the object file: every symbol, not only the exported ones; the lines and spans of the source that made the code; and the scopes and files. |

`ld69` uses this for its [label file](ld69-maps.md#the-label-file) (`-Ln`), which then has every
label rather than only the exports, and for its debug file
(`--dbgfile`), for debuggers and emulators. `.debuginfo +` in the
source does the same as `-g`.

### Legacy sources

| Option | |
|---|---|
| `--dialect NAME` | The source is written for a legacy assembler: `as9`, the Motorola freeware 6809 assembler, `a09`, L. C. Benschop's and Hermann Seib's, or `asmb`, TSC's 6809 assembler under FLEX. It is translated as `tr69` translates it, and assembled. Messages give the original's file and line numbers, and the listing shows the translated lines. |
| `--dialect-feature NAME` | With `--dialect`, read the dialect with an extension: `parentheses`, for terms grouped in `(` and `)`. |
| `--ld-config FILE` | With `--dialect`, also write to `FILE` the linker configuration that the translation implies: each `ORG` at its address, in S-records, or in a FLEX binary for `asmb`. With `-A`, the configuration that places the blocks (see [Blocks placed by `.org`](ca69-segments.md#blocks-placed-by-org--a)). |

[Legacy dialects](ca69-dialects.md) says more, and the chapter on
[tr69](tr69.md) describes the translation.

### Help

| Option | |
|---|---|
| `-h`, `--help` | Print a summary of the options, and exit. |
| `-V`, `--version` | Print the version, and exit. |

### Debugging

These options are for seeing what ca69 makes of a source. They write
no object file.

| Option | |
|---|---|
| `--dump-code` | Assemble the source, and print each statement's line, segment, address and bytes. Outside `.org`, the address is the offset in the segment. `..` is a byte the linker fills in. |
| `--dump-tokens` | Print the tokens of the source file, one a line, with their line and column, and stop. |

For example, for this source, `example.s`:

```ca69
{{#include ../examples/ca69/example.s}}
```

`ca69 --dump-code example.s` prints

```
{{#include ../examples/ca69/example.dump}}
```

`jsr putc` is extended addressing (`$BD`), with an address the linker
fills in, since `putc` is imported.
