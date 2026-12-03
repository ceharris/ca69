# Legacy dialects

Many 6809 programs were written for older assemblers, whose sources
ca69 doesn't read as they are: labels without colons, comments without
`;`, `FCB` and `EQU` for `.byte` and `=`, expressions worked out from
left to right. ca69 can read such a source in two ways:

- **Translate it once** with `tr69`, which writes a ca69 source that
  makes the same bytes, and work on that from then on. This is the way
  for a program that is to be kept and changed.
- **Assemble it as it is** with `ca69 --dialect`, which translates it
  as it is read. This is the way for a program kept in its original
  form, such as one still built with the original assembler too.

Either way, the translation keeps the original's names, layout and
comments, and gives the bytes the original assembler gave, at the same
addresses. The dialects are `as9`, the Motorola freeware 6809
assembler; `a09`, the assembler of L. C. Benschop and Hermann Seib, in
which the Tandy Color Computer's ROM sources are written; and `asmb`,
TSC's 6809 assembler under FLEX.

```
ca69 --dialect as9 --ld-config hello.cfg hello.asm     # writes hello.o and hello.cfg
ld69 --config hello.cfg -o hello.s19 hello.o
```

An old source places its code with `ORG`, where a ca69 source leaves
that to the linker. `--ld-config` writes a linker configuration that
puts each `ORG`'s code at its address, as the original assembler did,
in S-records, or for `asmb` in a FLEX binary (link it with `-e
__TRANSFER` when the source's `END` gives a transfer address). Use it
as it is, or as a start for your own.

Messages give the original file's name and line numbers. A warning
says where the original assembler did something unexpected, such as
keeping only the low byte of a value too large for a byte, which the
translation copies. The listing (`-l`) shows the lines as translated,
which is how to see what ca69 made of a line.

An `a09` source may assemble in versions, chosen by `if`s on values
a09's `-D` gives: `-D NAME=VALUE` gives them here, to `tr69` and to
`ca69 --dialect a09` alike, and the translation is of that version.
For `asmb`, `-D A=TEXT` (and `B`, `C`) gives the text of ASMB's
command-line parameters `&A`, `&B` and `&C`.

`--dialect-feature parentheses` reads `as9` sources written with
parentheses in expressions, which `as9` itself doesn't have.

[tr69, the translator](tr69.md) describes the translation, the
configuration and the warnings in full.
