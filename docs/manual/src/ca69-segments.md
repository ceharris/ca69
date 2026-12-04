# Segments

Everything a source assembles goes into a *segment*: a named stream of
code or data that the linker places in memory as a whole. A module
usually has a few, one for each kind of memory its contents belong in:
code and constant data in ROM, variables in RAM.

```ca69
{{#include ../examples/ca69/segments.s}}
```

The assembler doesn't decide where a segment goes. It assembles each
segment's contents as though the segment started at 0, and leaves the
addresses that depend on where it is for the linker to fill in. The
linker's [configuration](ld69-config.md) names each segment and the memory it goes in,
and the linker joins the segments of the same name from every module,
one after another.

## Choosing the segment

`.segment "NAME"` makes `NAME` the current segment: what follows goes
there, after whatever the module put there before. A source starts in
`CODE`. These are short for the segments most programs use:

| Directive | Same as |
|---|---|
| `.code` | `.segment "CODE"` |
| `.rodata` | `.segment "RODATA"` |
| `.data` | `.segment "DATA"` |
| `.bss` | `.segment "BSS"` |

Segment names are written like symbol names: a letter or `_`, then
letters, digits and `_`. The names mean nothing to ca69 beyond that;
what goes where is up to the linker's configuration.

`.pushseg` saves the current segment, and `.popseg` makes it current
again, which suits an included file or a macro that puts something in
another segment and returns to the one it was called from.

## Direct segments

`.segment "NAME": direct` declares a segment whose labels have the
direct address size: an instruction that uses one as an address gets
direct addressing, wherever the segment is placed. The linker keeps a
direct segment within one 256-byte page. See "The direct page" in
[Instructions and operands](ca69-instructions.md#the-direct-page).

`: absolute` declares the usual kind, which is what a segment is when
nothing is said. A later `.segment` for the same name may leave the
attribute out, but can't give the other one, and `CODE` can't be
direct.

## Reserving space

`.res count` reserves `count` bytes, and `.res count, value` reserves
them filled with `value`:

```ca69
buffer: .res    64               ; 64 bytes, uninitialized
table:  .res    16, $FF          ; 16 bytes of $FF
```

Without a value, the bytes are *uninitialized*: the program can't
count on what they hold. They take up room in the segment, but have no
contents, so the linker writes nothing for them in S-records and Intel
HEX, and in a binary image puts its fill value there only when bytes
after them need it. Variables in RAM are reserved this way, usually in
a segment of their own (`BSS`, `DATA`), which the linker's
configuration can mark as [`type = bss`](ld69-config.md#segments) so that bytes with contents
there are an error.

`.align n` pads to the next address that is a multiple of `n`, a
power of two up to `$10000`, and `.align n, value` fills the padding
with `value`. Since the padding depends on where the segment starts,
`.align` also tells the linker to start the segment at a multiple of
`n`.

## Code at a fixed address

`.org address` assembles what follows for `address`, in the current
segment: labels there are constants, and nothing is left for the
linker to fill in. `.reloc` goes back to relocatable addresses,
continuing after the bytes `.org` made.

This is for code that runs somewhere other than where it is stored,
such as a routine copied from ROM to RAM. The bytes stay in their
segment, and the linker still places the segment where its
configuration says; `.org` changes only the addresses the code is
assembled for.

```ca69
        .segment "RAMCODE"
        .org    $0400            ; copied to $0400 to run
fast:   lda     #1
        bra     fast
end_fast:
        .reloc
fast_size = end_fast - fast      ; the bytes to copy
```

`.org` applies to the segment it is in: switching to another segment
and back returns to the address it had reached. Its address must be a
constant known on its line, and code can't go past `$FFFF`. In an
`.org` region, `.align` pads to a multiple of the address, and doesn't
change the segment's alignment.

A program for a known machine can also be written in one segment that
starts with `.org`, and linked with a configuration that places the
segment at that address, or, with `-A`, as blocks that need no
configuration of your own (below).

## Blocks placed by `.org` (`-A`)

A small program, an example, or code to load into RAM through a monitor
often has nothing to gain from segments: all it needs is for its bytes
to go where its `.org`s say. With `-A` (`--absolute`), ca69 assembles
such a source so: each `.org` starts a *block*, a segment of its own
named from its address (`ORG_1000`; `ORG_1000_2` for another `.org`
to the same address), and `--ld-config FILE` writes the linker
configuration that places each block at its address.

```ca69
        .org    $1000            ; the program
start:  ldx     #message
        jsr     puts
        swi
message:
        .byte   "HELLO", 13, 10, 0

        .org    $1100            ; its subroutine
puts:   lda     ,x+
        beq     @done
        sta     $FF01
        bra     puts
@done:  rts
```

```
ca69 -A --ld-config hello.cfg hello.s     # writes hello.o and hello.cfg
ld69 --config hello.cfg -o hello.bin hello.o
```

The configuration has one memory area, `MAIN`, from the lowest block's
address up, with each block's segment placed at its address, in order
of address. The output is a raw binary that runs from the lowest block
to the last byte with a value; gaps between blocks, and reserved space,
are filled with `$00`. Edit the `FILES` section's format to `srec` or
`ihex` for S-records or Intel HEX, which hold only the bytes with
values, each at its address. The configuration is ordinary, so it can
also be edited in other ways, or kept and used again.

- Within a block, `.org` works as anywhere: labels are constants, and
  `.align` pads to a multiple of the address.
- Constants, macros and the like can come before the first `.org`, but
  code, reserved space, a label or `*` there is an error: nothing
  says where it would go.
- `.segment`, `.code`, `.rodata`, `.data`, `.bss` and `.reloc` are
  errors: the blocks are the only segments. `.pushseg` and `.popseg`
  can still go back to a block, to add to its end.
- Blocks that overlap are an error, reserved space included, reported
  at the later block's `.org`.
- A source assembled with `-A` is a whole program, linked alone.
