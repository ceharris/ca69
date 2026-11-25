# Libraries and finding files

## Libraries

A library is a collection of object files, its *members*, made with
[`ar69`](ar69.md). Given a library, `ld69` links only the members the program
needs, so a library of routines can be shared by programs that use
different parts of it.

```
ar69 r board.lib acia.o timer.o keypad.o
ld69 -C rom.cfg -o rom.s19 main.o board.lib
```

`ld69` tells a library from an object file by its contents, so a
library can have any name; its name matters only for where it is
looked for (below).

### Which members are linked

The files on the command line are linked in order. When `ld69` comes
to a library, it links each member that exports a name that what has
been linked so far imports and nothing exports. A member linked this
way may import names of its own, which other members then supply, so
the library is searched again, until no more members are needed. The
members are linked in the order they are in the library.

So a library must come after the files that need its members: in
`ld69 ... board.lib main.o`, nothing needs the library when `ld69`
comes to it, and `main.o`'s imports from it are left without
definitions. A library whose members need another library's must come
before it.

Besides imports in objects, these make `ld69` link the member that
exports a name:

- `-u NAME` (or `--force-import`) on the command line;
- `.forceimport NAME` in a source, which writes the import even if
  nothing uses the name;
- `type = import` in the configuration's `SYMBOLS`;
- `-e NAME`, the entry point.

Names defined with `-D`, or exported by the configuration, count as
exported, so they don't pull in members that export them; a `weak`
symbol of the configuration doesn't count, so a member that exports
the name is linked, and its value is used.

In messages and the map file, a member is named with its library:
`board.lib(acia.o)`.

## Finding files

A file named on the command line is looked for by the kind of file
its name says it is:

| Name | Looked for in |
|---|---|
| ends in `.lib` or `.a`, or given with `--lib` | the current directory, then each `-L` (`--lib-path`) directory, in order, then the directory named by `LD69_LIB` |
| ends in `.o` or `.obj`, or given with `--obj` | the current directory, then each `--obj-path` directory, in order, then the directory named by `LD69_OBJ` |
| anything else | as given |

The endings may be written in either case. `--lib` and `--obj` let a
file with another name be searched for:

```
ld69 -C rom.cfg -o rom.s19 -L ../lib main.o board.lib
ld69 -C rom.cfg -o rom.s19 main.o --lib ../lib/board
```

`LD69_LIB` and `LD69_OBJ` each name one directory, for libraries and
objects kept in one place for all projects. A file in none of the
places is an error: "input file 'board.lib' not found".
