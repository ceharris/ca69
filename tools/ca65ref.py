#!/usr/bin/env python3
"""Generate and check the expected images of the tests compared with ca65.

Each test in tests/ca65 is a source, NAME.s, that doesn't depend on the
CPU, so ca65 (for the 6502) and ca69 assemble it to the same bytes. This
tool assembles each with ca65 and links it with ld65, using NAME.cfg if
there is one and ca65.cfg otherwise, and writes the image as NAME.bin
(update) or compares the image with NAME.bin (check). ctest assembles and
links the same sources with ca69 and ld69 and compares their images with
NAME.bin. tests/ca65/README.md describes the tests.

A test of several modules is a directory, NAME, holding the modules
(every .s file in it) and a file `link` that says which libraries to make
of them (with ar65) and how to link them:

    library LIB MODULE...    LIB's members, MODULE.o..., in that order
    link ARG...              ld65's files and options (after -C and -o)

(`#` starts a comment.) Its image is NAME.bin and its configuration
NAME.cfg or ca65.cfg, beside the directory, as for a single source.

Anything ca65 or ld65 prints (a warning, say, or the text of an .out)
counts as a failure, so that the expected images come from clean builds.

This is a developer tool: the build and the regular test suite never run it.

    ca65ref.py update [--cc65-bin DIR] FILE_OR_DIR...
    ca65ref.py check  [--cc65-bin DIR] FILE_OR_DIR...
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from typing import List, Optional, Tuple

SHARED_CONFIG = "ca65.cfg"


LINK_FILE = "link"


def is_multi(path: str) -> bool:
    """Whether a path is a test of several modules (a directory with a link file)."""
    return os.path.isfile(os.path.join(path, LINK_FILE))


def collect_sources(paths: List[str]) -> List[str]:
    """The tests named: sources, and directories of tests of several modules."""
    sources = []
    for path in paths:
        if is_multi(path):
            sources.append(path.rstrip("/"))
        elif os.path.isdir(path):
            for name in sorted(os.listdir(path)):
                full = os.path.join(path, name)
                if name.endswith(".s") or is_multi(full):
                    sources.append(full)
        else:
            sources.append(path)
    return sources


def base_of(test: str) -> str:
    """A test's path without .s: where its .bin and .cfg are."""
    return test[:-2] if test.endswith(".s") else test


def config_for(test: str) -> str:
    own = base_of(test) + ".cfg"
    if os.path.exists(own):
        return own
    return os.path.join(os.path.dirname(test), SHARED_CONFIG)


def read_link_file(path: str) -> Tuple[List[Tuple[str, List[str]]], List[str]]:
    """A link file's libraries (name, modules) and the linker's arguments."""
    libraries = []
    link_args = None
    with open(path) as f:
        for number, line in enumerate(f, 1):
            words = line.split("#", 1)[0].split()
            if not words:
                continue
            if words[0] == "library" and len(words) >= 3:
                libraries.append((words[1], words[2:]))
            elif words[0] == "link" and len(words) >= 2 and link_args is None:
                link_args = words[1:]
            else:
                raise ValueError(f"{path}:{number}: expected 'library LIB MODULE...' "
                                 "or one 'link ARG...'")
    if link_args is None:
        raise ValueError(f"{path}: no 'link' line")
    return libraries, link_args


def run(cmd: List[str], cwd: str) -> Optional[str]:
    """Run a command; return None on success, or what went wrong."""
    proc = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if proc.returncode != 0 or proc.stderr or proc.stdout:
        shown = " ".join(cmd)
        output = (proc.stdout + proc.stderr).rstrip()
        return f"{shown} (exit status {proc.returncode})\n{output}"
    return None


def build_multi(cc65_bin: str, test: str, workdir: str) -> Tuple[Optional[bytes], Optional[str]]:
    """Assemble, archive and link a test of several modules; return the image or an error."""
    try:
        libraries, link_args = read_link_file(os.path.join(test, LINK_FILE))
    except ValueError as e:
        return None, str(e)
    config = os.path.abspath(config_for(test))
    if not os.path.exists(config):
        return None, f"no configuration: {config}"
    srcdir = os.path.abspath(test)
    # Objects and libraries go to a directory of their own, named as the
    # link file names them; the modules are read where they are.
    outdir = os.path.join(workdir, os.path.basename(test))
    os.makedirs(outdir)
    err = None
    for name in sorted(os.listdir(srcdir)):
        if name.endswith(".s") and err is None:
            err = run([os.path.join(cc65_bin, "ca65"), "-o",
                       os.path.join(outdir, name[:-2] + ".o"), name], srcdir)
    for lib, modules in libraries:
        if err is None:
            err = run([os.path.join(cc65_bin, "ar65"), "r", lib] + [m + ".o" for m in modules],
                      outdir)
    image = os.path.join(outdir, "image.bin")
    if err is None:
        err = run([os.path.join(cc65_bin, "ld65"), "-C", config, "-o", image] + link_args, outdir)
    if err is not None:
        return None, err
    with open(image, "rb") as f:
        return f.read(), None


def build(cc65_bin: str, source: str, workdir: str) -> Tuple[Optional[bytes], Optional[str]]:
    """Assemble and link a source with ca65 and ld65; return the image or an error."""
    if is_multi(source):
        return build_multi(cc65_bin, source, workdir)
    srcdir = os.path.dirname(os.path.abspath(source))
    name = os.path.splitext(os.path.basename(source))[0]
    obj = os.path.join(workdir, name + ".o")
    image = os.path.join(workdir, name + ".bin")
    config = os.path.abspath(config_for(source))
    if not os.path.exists(config):
        return None, f"no configuration: {config}"
    # Run in the source's directory, so .include and .incbin find the files
    # next to it.
    err = run([os.path.join(cc65_bin, "ca65"), "-o", obj, os.path.basename(source)], srcdir)
    if err is None:
        err = run([os.path.join(cc65_bin, "ld65"), "-C", config, "-o", image, obj], srcdir)
    if err is not None:
        return None, err
    with open(image, "rb") as f:
        return f.read(), None


def first_difference(a: bytes, b: bytes) -> str:
    for i, (x, y) in enumerate(zip(a, b)):
        if x != y:
            return f"offset {i:#x}: expected {x:02x}, ca65 gives {y:02x}"
    return f"lengths differ: expected {len(a)} bytes, ca65 gives {len(b)}"


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Generate and check the expected images of the tests compared with ca65.")
    parser.add_argument("command", choices=("check", "update"))
    parser.add_argument("paths", nargs="+",
                        help="NAME.s files, tests of several modules, or directories of tests")
    found = shutil.which("ca65")
    parser.add_argument("--cc65-bin", default=os.path.dirname(found) if found else None,
                        help="directory holding ca65, ar65 and ld65 (default: found on PATH)")
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()

    if not args.cc65_bin:
        parser.error("ca65 not found; use --cc65-bin DIR")
    sources = collect_sources(args.paths)
    if not sources:
        print("no sources found", file=sys.stderr)
        return 2

    failed = changed = 0
    with tempfile.TemporaryDirectory() as workdir:
        for source in sources:
            image, err = build(args.cc65_bin, source, workdir)
            if err is not None:
                print(f"{source}: {err}", file=sys.stderr)
                failed += 1
                continue
            expected_path = base_of(source) + ".bin"
            expected = None
            if os.path.exists(expected_path):
                with open(expected_path, "rb") as f:
                    expected = f.read()
            if args.command == "update":
                if expected != image:
                    with open(expected_path, "wb") as f:
                        f.write(image)
                    changed += 1
                    print(f"{expected_path}: {'written' if expected is None else 'changed'}")
                elif args.verbose:
                    print(f"{expected_path}: unchanged")
            elif expected is None:
                print(f"{expected_path}: missing", file=sys.stderr)
                failed += 1
            elif expected != image:
                print(f"{expected_path}: differs from ca65 ({first_difference(expected, image)})",
                      file=sys.stderr)
                failed += 1
            elif args.verbose:
                print(f"{expected_path}: ok")

    if args.command == "update":
        print(f"{changed} of {len(sources)} image(s) written; {failed} failure(s)")
    else:
        print(f"{len(sources) - failed} of {len(sources)} image(s) agree with ca65")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
