# Symbols and scopes

A symbol is a name with a value. ca69 has four kinds:

- a **label**, the address of a statement (`loop:`);
- a **constant**, defined once with `=` (`size = 128`);
- a **variable**, defined and changed with `.set` (`n .set n + 1`);
- an **import**, a name another module defines (`.import putc`).

Each also has an *address size*, direct or absolute, which decides
whether an instruction that uses it as an address gets direct
addressing (see "The direct page" in
[Instructions and operands](ca69-instructions.md#the-direct-page)).

## Labels

`name:` defines a label with the address of its statement, as [The
source](ca69-source.md) describes. A label on a line that also changes the segment or
the address (`.segment`, `.org`) has the address from before the
change.

### Cheap locals

A label whose name starts with `@` is a *cheap local*: it belongs to
the ordinary label or constant defined before it, and is known only
until the next one. So the same short names (`@loop`, `@done`) can be
used in each routine:

```ca69
clear:  ldx     #buffer
@loop:  clr     ,x+
        cmpx    #buffer_end
        bne     @loop
        rts

copy:   ldx     #source          ; a new @loop from here on
@loop:  lda     ,x+
        sta     ,y+
        bne     @loop
        rts
```

A cheap local can't come before the first ordinary label or constant,
nor be exported or imported. Any definition of an ordinary name starts
a new set of cheap locals, a constant included, so a `=` between a
cheap local and a use of it hides it. `.proc` starts a new set too (see
below), and so does the end of any scope; a macro's expansion doesn't.
A cheap local can start with `?` instead: `.localchar '?'` makes `?`
the character that starts them from there on, and `.localchar '@'`
makes it `@` again. These are the only two characters it can be.

### Unnamed labels

A colon alone is an unnamed label. `:+` refers to the next one, `:-`
to the one before, and `:++`, `:--` and so on to those further away.
They suit short jumps that need no name:

```ca69
        lda     count
        beq     :+               ; skip the decrement when it's zero
        deca
:       sta     count
```

Unnamed labels don't depend on scopes, and can't be exported.

## Variables

`.set` defines a name that can be given another value later:

```ca69
offset  .set    0
field1  = offset
offset  .set    offset + 2
field2  = offset
```

Each use of a variable has its value at that point. The value must be
a constant known on the line. A variable can't also be defined with
`=` or as a label, and can't be exported.

## Scopes

A *scope* keeps like names separate: the same name can be defined in two
scopes with no clash. The source starts in the outermost scope, the
file's, and these directives open other scopes:

- `.proc name` ... `.endproc` defines the label `name` and opens a
  scope of that name, for a routine's own names. It also starts a new
  set of cheap locals.
- `.scope name` ... `.endscope` opens a scope without defining a
  label. The name can be left out, for a scope no one needs to name.
- `.struct`, `.union` and `.enum` give their members a scope (see
  [Structures, unions and enums](ca69-structures.md)).

An unqualified name referenced within a scope is first resolved within that scope, and then in each scope surrounding scope, out to the file's scope. A reference to a name defined in any other scope must be qualified using `::`: `acia::data` is `data` as defined within the scope `acia` (or one of its surrounding scopes). The form `::name` is used to reference `name` in the file's scope. `scope::name = value` defines a name in another scope.

```ca69
{{#include ../examples/ca69/scopes.s}}
```

Here `print` and `delay` each have their own `@` labels, `putc` is
`print::putc` (another routine could have a `putc` of its own),
`newline` is found in the file's scope from inside `print`, and
`acia::data` reaches into the scope `acia`. A scope must be opened
before a name in it is used with `::`, so `acia` comes first.

Once a name from a surrounding scope has been used in a scope, defining the
same name in that scope is an error, since the earlier use would then
mean something else:

```ca69
v       = 1
        .proc   p
        .byte   v                ; the file's v
v       = 2                      ; an error: v was used here already
        .endproc
```

`.sizeof(name)` of a `.proc` or `.scope` is the number of bytes it put
into the segment it was opened in. It may be used anywhere after the
scope is opened, inside it too, since ca69 works it out once the code
is laid out.

## Modules

A module shares names with other modules through the linker:

| Directive | |
|---|---|
| `.export name, ...` | Make labels or constants of this module known to others. |
| `.import name, ...` | Use names that another module exports. |
| `.global name, ...` | Export each name if this module defines it, and import it otherwise. Useful in a file of declarations that several modules include. |
| `.exportdp`, `.importdp`, `.globaldp` | The same, for names with the direct address size. |
| `.forceimport name, ...` | Import names even if nothing in the module uses them, so that the linker links what defines them. |

An import used nowhere isn't written to the object file. `.export name
= value` (and the same with `.exportdp` and `.global`) defines a
constant and exports it in one line.

`.import` gives a name the absolute address size, and `.importdp` the
direct one; `name: direct` or `name: absolute` in the list says it for
one name (`.import ptr: direct, table`). An export has the address size
it is declared with, or else its value's: a label in a direct segment
is direct.

A module exports names without their scopes: `.export` inside a
`.proc` exports the proc's name under its plain name, and two scopes
exporting the same name is an error. A name `.export` doesn't find in will be searched in the surrounding scopes..

## References

A symbol is *referenced* once a line uses it in an expression, or
exports it. `.referenced(name)` tells whether it has been so far, and
`.ifref name` and `.ifnref name` assemble lines only if it has, or
hasn't. That lets a file of routines assemble only the ones a program
uses, if it comes after the code that uses them. `.referto name` (or
`.refto`) marks a name as referenced without using it.

## Names outside the assembler

Messages, and the debug information that `-g` writes, give names with
their scopes, `print::putc` or `print::@next`. So does `ld69`'s
[label file](ld69-maps.md#the-label-file) (`-Ln`), as `print::putc=0x...`. Exports are always plain names.
