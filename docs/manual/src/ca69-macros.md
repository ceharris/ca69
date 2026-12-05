# Macros and .repeat

A macro is a named piece of source that is assembled wherever its name
is written, with arguments put in place of its parameters. `.repeat`
assembles a piece of source a number of times.

```ca69
{{#include ../examples/ca69/macros.s}}
```

## Defining a macro

```ca69
        .macro  name param1, param2, ...
        ; the body
        .endmacro
```

`.mac` is short for `.macro`, and `.endmac` for `.endmacro`. The
body is the lines up to `.endmacro`. Nothing in it
is assembled where it is defined: ca69 keeps its tokens, and assembles
them at each call. The parameters are names, separated by commas; a
macro may have none.

A macro's name is case-sensitive, like a symbol's, and can't be the
name of an instruction of the current CPU or of a directive. A macro
can't be defined inside another, and one in lines that a conditional
skips isn't defined. `.delmacro name` (or `.delmac`) deletes a macro,
and `.definedmacro(name)` tells whether there is one.

## Calling a macro

A macro is called by writing its name at the start of a statement,
followed by its arguments, separated by commas. A label before the
call is defined at the call's address.

Each argument is a list of tokens, and replaces its parameter as
tokens, not as a value: with `m 1+1`, a body's `.byte p * 2` becomes
`.byte 1+1 * 2`, which is 3. Write the parentheses in the body
(`.byte (p) * 2`) where that matters. An argument that contains a
comma is written in braces, which aren't part of it: `m {1, 2}, 3`
has two arguments, `1, 2` and `3`.

Arguments may be left out at the end of the list, or left empty
between commas; such a parameter has no tokens. More arguments than
parameters is an error. In the body:

- `.paramcount` is the number of arguments written, empty ones
  included (`m 1,` has 2);
- `.ifblank param` and `.ifnblank param` assemble lines only if the
  argument is empty, or isn't;
- `.blank(tokens)` is 1 if there are no tokens, 0 if there are.

Since a body is assembled at each call, settings such as
`.feature lt_gt_bytes` and `.setdp` apply as they are at the call.

### Labels in a macro

A label in a body is defined again at every call, which is an error
from the second call on. Three ways round that:

- `.local name, ...` in the body makes each name new at each call, as
  `again` is in the example above. `.local` lines can be anywhere in
  the body.
- Unnamed labels (`:`, `:-`) are new at each use anyway.
- A cheap local (`@loop`) will clash with one of the same name in 
  the code surrounding a use of the macro, since a call doesn't 
  start a new set of them; use `.local` instead.

### Leaving early

`.exitmacro` (or `.exitmac`) ends the expansion at once, usually from
a conditional:

```ca69
        .macro  shift_left n
        .if     n = 0
        .exitmacro
        .endif
        .repeat n
        asla
        .endrepeat
        .endmacro
```

A conditional must end in the expansion it starts in; `.exitmacro`
ends those it is inside.

### Messages

An error in a macro's expansion is reported where the text it is
about was written: in the body, or, for an argument, in the call. A
note gives the call. With

```ca69
        .macro  load v
        lda     #v
        .endmacro

        load    10
        load    300
```

the value that doesn't fit is the argument, so:

```
m.s:6:17: error: value 300 doesn't fit in 8 bits (-128 to 255)
m.s:6:9: note: in a call of macro 'load'
```

Macros may call other macros, and define labels and segments, as any
source can, up to 256 expansions deep.

## .repeat

```ca69
        .repeat count[, name]
        ; the body
        .endrepeat
```

assembles the body `count` times, which must be a constant known on
the line. With a name, each use of the name in the body becomes the
number of the pass, from 0 to `count - 1`, as `i` is in the example's
table of squares. Repeats may be nested, each with a name of its own:

```ca69
        .repeat 4, row
        .repeat 4, col
        .byte   row * 16 + col
        .endrepeat
        .endrepeat
```

A count of 0 assembles nothing. In a macro, `.exitmacro` ends the
repeats it is in along with the expansion. `.endrep` is short for
`.endrepeat`.
