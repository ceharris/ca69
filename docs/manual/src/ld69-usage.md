# Running ld69

```
ld69 -C config [options] file...
```

`ld69` links object files and libraries into a program. The
configuration file (`-C`) says what memory the machine has, where each
segment goes, and what files to write; `-o` names the output file.

```
ld69 -C rom.cfg -o rom.s19 main.o acia.o
ld69 -C rom.cfg -o rom.s19 -m rom.map main.o board.lib
```

The files are linked in the order given. An object file is always
linked whole. A library is searched where it appears in the list, and
only its members that something before it needs are linked (see
[Libraries and finding files](ld69-libraries.md)).

## Messages

As with `ca69`, a problem is reported with where it is: a line of the
configuration file, or the line of the source that made the code a
fixup or import is in, so that an error in a value that doesn't fit is
reported where it was written:

```
main.s:12:17: error: value 300 doesn't fit in 8 bits (-128 to 255)
rom.cfg:11:5: error: segment 'DATA' isn't in any object file (add 'optional = yes' if it may be missing)
ld69: error: 'reset' is imported by -e, but nothing exports it
```

After an error, `ld69` goes on to find any others, but writes no
files at all, and exits with status 1. Warnings don't stop the link.

## Options

Options and files may be given in any order. An option that takes a
value takes it as the next word (`-o rom.s19`).

### The configuration and the output

| Option | |
|---|---|
| `-C FILE`, `--config FILE` | Read the linker configuration from `FILE`. Always needed. |
| `-o FILE` | Name the output file: what the configuration calls `%O`. The default is `a.out`. |
| `-e SYM`, `--entry SYM` | Give the program's entry point, an exported symbol or an address, for S-records' `S9` record, Intel HEX's start record and a FLEX binary's transfer address (see [Output formats](ld69-outputs.md#the-entry-point)). |

### Symbols

| Option | |
|---|---|
| `-D SYM[=VALUE]`, `--define SYM[=VALUE]` | Define the symbol `SYM`, as an object's export would. `VALUE` is `$` hex, `0x` hex, octal with a leading `0`, or decimal; without it, the value is 0. |
| `-S ADDR`, `--start-addr ADDR` | Set `%S`, the start address the configuration may use, from `$0000` to `$FFFF`. The default is `$200`, or the configuration's `STARTADDRESS`. |
| `-u SYM[:SIZE]`, `--force-import SYM[:SIZE]` | Import `SYM`, as if an object did, so that a library member exporting it is linked. `SIZE` is `absolute` (the default) or `direct`. |

`-D` gives a value to a symbol that the configuration or the program
leaves open, such as the size of a stack (see
[The configuration file](ld69-config.md#symbols)). It can't define a
name that an object or the configuration also defines, other than a
`weak` one in the configuration. The definition may follow `-D` in
the same word, `-DSTACK=$400`, or in the next, `-D STACK=$400`. Quote
a value with a `$` in it, or the shell takes the `$` as its own:
`-D 'STACK=$400'`.

### Libraries and files

| Option | |
|---|---|
| `--lib FILE` | Link `FILE` as a library, whatever its name, looked for as libraries are. |
| `--obj FILE` | Link `FILE` as an object file, whatever its name, looked for as object files are. |
| `-L DIR`, `--lib-path DIR` | Look for libraries in `DIR` too. |
| `--obj-path DIR` | Look for object files in `DIR` too. |

[Libraries and finding files](ld69-libraries.md) says where files are
looked for, and how the environment variables `LD69_LIB` and
`LD69_OBJ` add to the search.

### Maps, labels and debugging

| Option | |
|---|---|
| `-m FILE`, `--mapfile FILE` | Write a map file: each module's segments, where each segment was placed, and the exports and imports. |
| `-vm` | Make the map file verbose: list empty segments, and every export, not only those imported. |
| `-Ln FILE` | Write a label file: each symbol and its value, for a monitor, emulator or debugger. |
| `--label-format FMT` | Write the label file as `FMT`: `generic` (`NAME=0xVALUE` lines, the default) or `vice` (VICE's `al 00VALUE .NAME` lines). |
| `--dbgfile FILE` | Write a debug file in the format of cc65's, for debuggers and emulators that read those. |

These files are written only when the link succeeds. The chapter
[Map, label and debug files](ld69-maps.md) describes them.

### Help

| Option | |
|---|---|
| `-h`, `--help` | Print a summary of the options, and exit. |
| `-V`, `--version` | Print the version, and exit. |
