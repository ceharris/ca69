# Library link tests

Tests of `ld69` linking libraries (milestone 8, task 2): which members
it links, in what order, and where it finds the files. The fixture
`ld69_lib_setup` assembles the modules and makes these libraries with
`ar69`:

| Library | Members, in order |
|---|---|
| `a.lib` | `getc.o putc.o crlf.o puts.o` |
| `b.lib` | `puts.o putc.o getc.o` |
| `extra.lib` | `getc.o` |
| `libdir/alib` | `a.lib`, under a name without an extension |

`main.s` imports `puts`, which imports `putc`; `crlf.s` also imports
`putc`, and nothing imports `crlf` or `getc`. As ld65 does
(docs/PLAN.md, "Libraries (milestone 8)"), a library links the members
that what comes before it needs, members pulling in members before or
after them, and adds them in library order:

- `main.o a.lib extra.lib` gives `main`, `putc`, `puts`
  (`order-a.bin`; `extra.lib` adds nothing). `lib.map` is its map,
  which names the members `a.lib(putc.o)`.
- `main.o b.lib` gives `main`, `puts`, `putc` (`order-b.bin`).
- `-u crlf main.o a.lib` gives `main`, `putc`, `crlf`, `puts`
  (`forced.bin`).

The tests of `-D` (`ld69_define_*`) link `main.o` alone, with `puts`
defined on the command line: `define.bin` is `main` calling `$1234`,
and `define0.bin` calling `$0000` (a name alone, the value 0). They
were written by hand: `order-a.bin`'s first ten bytes, with the
`jsr`'s address changed.

## How the images were made

As for the other link tests, with lwasm (lwtools 4.23), from the same
code at fixed addresses, in the order each link gives. `forced.bin`, for
example, is `lwasm --6809 --format=raw -o forced.bin forced.asm` of:

```
        org $C000
start   ldx #msg
        jsr puts
        rts
msg     fcc "hi"
        fcb 0
putc    sta $e000
        rts
crlf    lda #$0d
        jsr putc
        lda #$0a
        jmp putc
puts    lda ,x+
        beq done
        jsr putc
        bra puts
done    rts
```

`order-a.bin` leaves out `crlf`, and `order-b.bin` also puts `puts`
before `putc`.
