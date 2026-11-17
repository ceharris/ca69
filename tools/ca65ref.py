#!/usr/bin/env python3
"""Generate and check the expected images of the tests compared with ca65.

Each test in tests/ca65 is a source, NAME.s, that doesn't depend on the
CPU, so ca65 (for the 6502) and ca69 assemble it to the same bytes. This
tool assembles each with ca65 and links it with ld65, using NAME.cfg if
there is one and ca65.cfg otherwise, and writes the image as NAME.bin
(update) or compares the image with NAME.bin (check). ctest assembles and
links the same sources with ca69 and ld69 and compares their images with
NAME.bin. tests/ca65/README.md describes the tests.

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


def collect_sources(paths: List[str]) -> List[str]:
    sources = []
    for path in paths:
        if os.path.isdir(path):
            sources.extend(os.path.join(path, name) for name in sorted(os.listdir(path))
                           if name.endswith(".s"))
        else:
            sources.append(path)
    return sources


def config_for(source: str) -> str:
    own = os.path.splitext(source)[0] + ".cfg"
    if os.path.exists(own):
        return own
    return os.path.join(os.path.dirname(source), SHARED_CONFIG)


def run(cmd: List[str], cwd: str) -> Optional[str]:
    """Run a command; return None on success, or what went wrong."""
    proc = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if proc.returncode != 0 or proc.stderr or proc.stdout:
        shown = " ".join(cmd)
        output = (proc.stdout + proc.stderr).rstrip()
        return f"{shown} (exit status {proc.returncode})\n{output}"
    return None


def build(cc65_bin: str, source: str, workdir: str) -> Tuple[Optional[bytes], Optional[str]]:
    """Assemble and link a source with ca65 and ld65; return the image or an error."""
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
    parser.add_argument("paths", nargs="+", help="NAME.s files or directories containing them")
    found = shutil.which("ca65")
    parser.add_argument("--cc65-bin", default=os.path.dirname(found) if found else None,
                        help="directory holding ca65 and ld65 (default: found on PATH)")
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
            expected_path = os.path.splitext(source)[0] + ".bin"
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
