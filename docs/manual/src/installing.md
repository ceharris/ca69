# Building and installing

The tools are built from their source with CMake and a C compiler.
They need nothing else: no libraries but the C library, and no other
programs at run time.

## What you need

- A C compiler for C11: GCC or Clang.
- CMake 3.20 or later.
- Git, to get the source.

Here is how to get them on each system.

### macOS

Apple's command-line tools have Clang and Git:

```
xcode-select --install
```

CMake comes from [Homebrew](https://brew.sh/):

```
brew install cmake
```

### Debian and Ubuntu

```
sudo apt install build-essential cmake git
```

Debian 12 and Ubuntu 22.04, and the releases after them, have a recent
enough CMake. Check with `cmake --version`.

### Fedora

```
sudo dnf install gcc make cmake git
```

### Windows

On Windows, build and run the tools under WSL2, the Windows Subsystem
for Linux. If you don't have it yet, open PowerShell as an
administrator and run

```
wsl --install
```

which installs WSL2 with Ubuntu. Then, in Ubuntu's shell, follow the
steps for Debian and Ubuntu above, and the rest of this chapter. Keep
your work in Ubuntu's own file system (under your home directory
there). The Windows drives, under `/mnt/c` and so on, work too, but
are much slower.

## Getting the source

```
git clone https://github.com/ceharris/ca69.git
cd ca69
```

The commands in the rest of this chapter are run in this directory.

## Building

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

The first command configures the build in the directory `build`, and
the second compiles the tools there. `-DCMAKE_BUILD_TYPE=Release`
makes optimized tools; without it, the build is a debug build, meant
for working on the tools themselves.

The tools are then in the build directory, each under `src`, as
`build/src/ca69/ca69`, `build/src/ld69/ld69`, and so on. You can run
them from there, or install them (below).

## Testing

```
ctest --test-dir build
```

runs the tests, which take a few seconds and need nothing that the
build doesn't. Every one should pass. If one doesn't, run it again
with `--output-on-failure` to see why, and please report it.

## Installing

```
sudo cmake --install build
```

installs the tools in `/usr/local`, which needs `sudo` on most systems.
To install them somewhere else, such as your own `~/.local`, give a
prefix:

```
cmake --install build --prefix ~/.local
```

Under the prefix, these are installed:

| Directory | |
|---|---|
| `bin` | The tools: `ca69`, `cl69`, `ld69`, `ar69`, `od69` and `tr69`. |
| `share/doc/ca69` | The license (`LICENSE`), and the source's `README.md`. |
| `share/man/man1` | The man pages, `ca69.1` and the others, if you built them with the manual (below). |

The prefix's `bin` directory needs to be on your `PATH`. `/usr/local/bin`
usually is. For `~/.local/bin`, if it isn't already, add a line like
this to your shell's startup file (`~/.bashrc` or `~/.zshrc`):

```
export PATH="$HOME/.local/bin:$PATH"
```

Then check that the shell finds the tools:

```
ca69 --version
```

which prints `ca69` and the version.

To uninstall, remove the files named in `build/install_manifest.txt`,
which `cmake --install` writes:

```
xargs rm < build/install_manifest.txt
```

(with `sudo` before `xargs` for `/usr/local`).

## Building this manual

This manual is in the source, in `docs/manual`, written in Markdown for
[mdBook](https://rust-lang.github.io/mdBook/). Building it needs:

- mdBook 0.5 or later: on macOS, `brew install mdbook`; elsewhere, a
  program from [mdBook's releases](https://github.com/rust-lang/mdBook/releases),
  or `cargo install mdbook` if you have Rust.
- Python 3.
- Google Chrome or Chromium, which makes the PDF.
- [pandoc](https://pandoc.org/), which makes the man pages: on macOS,
  `brew install pandoc`; on Debian and Ubuntu, `sudo apt install
  pandoc`; on Fedora, `sudo dnf install pandoc`.

Configure the build with the manual, and build it:

```
cmake -S . -B build -DCA69_MANUAL=ON
cmake --build build --target manual
```

The web pages are then in `build/manual/html`, starting from
`index.html`, the PDF is `build/manual/ca69-manual.pdf`, and the man
pages are in `build/man`. The build fails if a link in the manual
leads nowhere. Install as above, and the man pages are installed with
the tools: then `man ca69` shows the summary of `ca69`'s options.
