# ca69

[![CI](https://github.com/ceharris/ca69/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/ceharris/ca69/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

An assembler, linker and tools for the Motorola 6809 and the Hitachi
6309, after ca65 and ld65 of the [cc65](https://cc65.github.io/) suite:
sources in ca65's syntax, with the 6809's and 6309's instructions, and
linker configurations in ld65's.

| Tool | What it does |
|---|---|
| `ca69` | The assembler: a source file to an object file. |
| `ld69` | The linker: object files and libraries to a binary image, S-records or Intel HEX, placed as a configuration file says; also map, label and debug files. |
| `cl69` | The driver: assembles sources and links them in one command, as cc65's `cl65` does. |
| `ar69` | The librarian: object files to a library, from which `ld69` links only what a program needs. |
| `od69` | The object file dumper: what an object file or library holds. |
| `tr69` | The translator: a source for a legacy 6809 assembler (Motorola's freeware `as9`, `a09`, or TSC's FLEX assembler ASMB) to a ca69 source and linker configuration that make the same bytes; `ca69 --dialect` assembles such a source directly. |

They run on macOS, Linux, and Windows under WSL2.

## Building and installing

You need a C11 compiler (GCC or Clang) and CMake 3.20 or later, and
optionally [pandoc](https://pandoc.org/) for the man pages.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build
cmake --install build          # in /usr/local; --prefix DIR for elsewhere
```

When CMake finds pandoc, the build makes a man page for each tool,
and `cmake --install` installs them in `share/man/man1`; without
pandoc they are left out. (Install pandoc first, or configure again
after installing it.)

The manual's chapter
[Building and installing](docs/manual/src/installing.md) says more:
how to get the compiler, CMake and pandoc on each system, where things
are installed, and how to build the manual.

## Editing in VS Code

The [ca69 extension](https://marketplace.visualstudio.com/items?itemName=ceharris.ca69)
for Visual Studio Code highlights ca69 sources and ld69 configurations,
explains and completes what is written in them, and builds programs
with `cl69`: `code --install-extension ceharris.ca69`. It is on
[Open VSX](https://open-vsx.org/extension/ceharris/ca69) too, for
VSCodium and Cursor.

## Documentation

The user's manual is online at
<https://ceharris.github.io/ca69/>, and as a
[PDF](https://ceharris.github.io/ca69/ca69-manual.pdf). Its source is
in [`docs/manual`](docs/manual), written in Markdown for
[mdBook](https://rust-lang.github.io/mdBook/); built locally
(`cmake -DCA69_MANUAL=ON`, then the `manual` target), it is a set of
web pages and a PDF.

For those working on the tools: [`docs/PLAN.md`](docs/PLAN.md) has the
design, the decisions behind it and the milestones, and
[`docs/OBJECT.md`](docs/OBJECT.md) and
[`docs/LIBRARY.md`](docs/LIBRARY.md) specify the object file and
library formats.

## License

MIT; see [LICENSE](LICENSE).
