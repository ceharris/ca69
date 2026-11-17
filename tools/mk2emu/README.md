# mk2emu: the SB 6809 Mk2 in usim

An emulator of the SB 6809 Mk2 built on
[usim](https://github.com/raybellis/usim) (Ray Bellis; C++20, MPL-2.0),
and a script that checks that `ld69`'s output runs on it (milestone 4,
task 5; `docs/PLAN.md`, "Loading in an emulator"). Like
`tools/golden.py`, a developer tool: building ca69 and running its tests
never need it.

The machine (`mk2.cpp`):

- RAM from $0000 to $7FFF; ROM from $8000 to $FFFF, loaded from an Intel
  HEX file by usim's reader.
- An MC6850 ACIA at $80F0 (control/status) and $80F1 (data), on FIRQ,
  as the ROM's vectors have it. It is attached before the ROM, so it
  answers at those two addresses: usim gives each access to the first
  device attached there.

## Building

usim is checked out next to this repository, like lwtools:

```
git clone https://github.com/raybellis/usim ../usim
make -C tools/mk2emu                 # builds ../usim/libusim.a, then mk2emu
```

`USIM=/path/to/usim` uses another checkout; `EXTRA="..."` adds compiler
options (to usim's build too). On a Mac whose Command Line Tools have a
stale `/Library/Developer/CommandLineTools/usr/include/c++/v1` (a few
leftover files, so `#include <string>` fails), name the SDK's headers:

```
make -C tools/mk2emu EXTRA="-nostdinc++ -isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"
```

## Running

```
tools/mk2emu/mk2emu rom.hex                      # the console on the terminal; ~. quits
tools/mk2emu/mk2emu -l prog.hex rom.hex          # also load a program into RAM
tools/mk2emu/mk2emu -l prog.hex -i input rom.hex # type input from a file
```

- `-l file` loads an Intel HEX file into RAM, checking each record
  strictly (checksum, byte count, type 00 or 01 only, addresses in
  RAM); it may be given more than once.
- `-i file` types the file's bytes into the ACIA, starting once the
  monitor has printed its first prompt (`>`): the ROM resets the ACIA as
  it starts, which would lose a character received before. Output goes
  to stdout, and the run ends `-c cycles` (default 2000000) after the
  last character of input has been taken.

## The check

```
tools/mk2emu/check.py [--build build] [--emu tools/mk2emu/mk2emu] [-v]
```

assembles the Mk2 ROM (`tests/link/mk2`) and `hello.s` with `ca69`,
links the ROM (`mk2-ihex.cfg`) and the program (`hello.cfg`, at $1000)
as Intel HEX with `ld69`, runs the ROM with the program loaded into RAM,
types `1000K` (the monitor's call command), and checks that the program
prints `Hello from ca69 and ld69!` and that the monitor's prompt comes
back. `-v` shows what the Mk2 printed:

```
SB 6809 Mk2 Monitor

0000> 1000K
Hello from ca69 and ld69!
1000>
```

The program is loaded by the emulator, not typed into the monitor's `H`
(Intel HEX load) command: that command can't read standard records in
the ROM as it is (`ihex_load`'s `@read_byte` wants a digit count of
exactly 2, but `hex2bin` counts the whole run of digits, which
`address_arg` relies on). The ROM's monitor was ported from a 6502
version and its loader was never used; the port in `tests/link/mk2`
keeps the ROM as it is.

On the Mk2 itself, the same `hello.hex` can be loaded by other means
(or the ROM fixed); `hello.s` uses only `cputs` at $854D, from
`tests/link/mk2/mk2.map`.
