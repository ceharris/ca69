# Conditional assembly

Conditional assembly assembles some lines and skips others, depending
on values and names known while assembling. One source can then serve
several machines, or a debugging build and a normal one.

```ca69
        .if     BAUD = 9600
        lda     #ACIA_9600
        .elseif BAUD = 19200
        lda     #ACIA_19200
        .else
        .error  "BAUD must be 9600 or 19200"
        .endif
```

## .if and the rest

`.if expr` assembles the lines after it if `expr` isn't 0. `.elseif
expr` (any number of them) and `.else` give other branches, and
`.endif` ends the conditional. Only the first branch whose condition
is true is assembled. Conditionals can be nested.

The condition must be a constant known at that point: numbers, and
constants already defined. A name not yet defined is an error, not
false, and so is a label's address, which isn't known until the
program is linked. Both sides of `&&` and `||` are worked out, so
`.if .defined(c) && c > 1` is an error when `c` isn't defined; nest the
tests instead:

```ca69
        .ifdef  c
        .if     c > 1
        ; ...
        .endif
        .endif
```

Skipped lines aren't read, beyond what it takes to find the
conditional directives in them. A conditional must end in the file, or
the macro expansion, that it starts in.

These test other things than a value:

| Directive | Assembles the lines after it if |
|---|---|
| `.ifdef name` | `name` is defined at this point, as a label or constant (not an import) |
| `.ifndef name` | it isn't |
| `.ifconst expr` | `expr` is a constant known at this point |
| `.ifnconst expr` | it isn't |
| `.ifblank tokens` | there are no tokens (for a macro's arguments) |
| `.ifnblank tokens` | there are |
| `.ifref name` | `name` has been used so far |
| `.ifnref name` | it hasn't |

The functions `.defined()`, `.const()`, `.blank()` and `.referenced()`
give the same tests as values, to combine in an `.if`.

## Choosing from the command line

`-D NAME` or `-D NAME=VALUE` on the command line defines a constant
before the first line (see [Running ca69](ca69-usage.md#symbols)), for
a source to test:

```ca69
        .ifdef  DEBUG
        jsr     dump_registers
        .endif
```

```
ca69 -D DEBUG monitor.s
```

## Include guards

A file of definitions that several files include can keep itself from
being read twice:

```ca69
        .ifndef BOARD_INC
BOARD_INC = 1
acia_status = $A000
acia_data   = $A001
        .endif
```

## Messages

| Directive | |
|---|---|
| `.error "message"` | Report an error at this line; no object file is written. |
| `.warning "message"` | Report a warning at this line. |
| `.out "message"` | Print the message, as it is, while assembling. |
| `.fatal "message"` | Report an error and stop assembling at once. |

These are usually in a conditional, as the first example's `.error`
is.

## Assertions

`.assert expr, action[, "message"]` checks that `expr` is true (not 0),
which may depend on addresses known only once the program is linked:

```ca69
        .assert end_code - start_code <= $800, error, "the code is too long"
        .assert buffer & $FF = 0, lderror, "buffer must start a page"
```

The action says what a failed assertion is, and who checks it:

| Action | |
|---|---|
| `error` | An error. ca69 checks it if the value is known while assembling, and `ld69` otherwise. |
| `warning` | A warning, checked in the same way. |
| `lderror` | An error, always checked by `ld69`. |
| `ldwarning` | A warning, always checked by `ld69`. |

ca69 checks its assertions once the whole source has been read, so the
expression may use names defined later. Without a message, a failed
assertion says "assertion failed".
