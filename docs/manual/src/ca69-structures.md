# Structures, unions and enums

A structure names the parts of a record in memory, with their offsets
from its start and their sizes. A union names parts that share the
same bytes. An enum names a list of values. None of them assembles any
bytes: they define constants, which code uses as offsets and values.

```ca69
{{#include ../examples/ca69/structs.s}}
```

## Structures

```ca69
        .struct name
        member  storage [count]
        ...
        .endstruct
```

Each member is a name, how much space it takes, and optionally how
many of them there are:

| Storage | Bytes |
|---|---|
| `.byte` (`.byt`) | 1 |
| `.word`, `.dbyt`, `.addr` | 2 |
| `.dword` | 4 |
| `.res n` | `n` |
| `.tag name` | the size of the structure or union `name` |

So `name .byte 6` is six bytes. The name may be left out, for space
nothing refers to. A member is a constant, the offset of its first
byte from the start of the structure, and is named with the
structure's name, `sprite::kind`. Offsets work with indexed
addressing, where the register holds the record's address:
`sta sprite::kind,x`.

`.sizeof(name)` is the size of a structure, and `.sizeof(name::member)`
the size of a member, so `.sizeof(sprite::name)` is 6.

`.org offset` inside a structure makes the next member start at
`offset`, without changing the structure's size.

## Unions

`.union` ... `.endunion` is written as a structure is, but its members
all start at offset 0, and its size is that of its largest member.
A union inside a structure, as in the example, puts its members at
the same offset in the structure: `speed` and `timer` are both at 5.

Structures and unions can be nested. A nested structure or union
without a name adds its members to the one surrounding it. One with a name is a structure of its own, whose offsets start at 0, though its size counts in surrounding structure.

## Reserving space for a structure

`.tag name` reserves the size of a structure or union, uninitialized,
as `.res` would. `.tag name, count` reserves `count` of them. A label
on the line has the structure's size, for `.sizeof`:

```ca69
player: .tag    sprite           ; .sizeof(player) is 12
```

## Enums

```ca69
        .enum   name
        member  [= value]
        ...
        .endenum
```

Each member is a constant: the value given, or 1 more than the member
before (0 for the first). The value can be any expression, even one
known only when linking. Members are named with the enum's name,
`state::moving`.

## Names

A named structure, union or enum gives its members a scope of their
own, so two structures can both have a member `xpos`. One without a
name defines its members in the current scope:

```ca69
        .enum
        red
        green
        blue
        .endenum
        lda     #green           ; 1
```

Inside a structure or enum, lines can use conditionals and call
macros, but other directives are errors.
