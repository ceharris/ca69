#!/usr/bin/env python3
"""Generate and check the expected S-records of the tests compared with a09.

Each test in tests/a09 is a source for a09, the 6809 assembler of
L. C. Benschop and Hermann Seib, NAME.asm. This tool assembles each with
a09 and writes the S-records a09 makes as NAME.s19 (update), or compares
them with NAME.s19 (check). ctest translates the same sources with tr69,
assembles and links them with ca69 and ld69, and compares the result with
NAME.s19 as memory. tests/a09/README.md describes the tests.

A source's lines "; -D NAME=VALUE", before its first statement, give the
values tr69's -D gives. Stock a09's own -D defines nothing a source can
use, so this tool gives a09 the values as EQUs, in a file it reads first.

A source a09 reports errors in fails; what a09 prints is shown with
--verbose.

This is a developer tool: the build and the regular test suite never run it.

    a09ref.py update [--a09 PATH] FILE_OR_DIR...
    a09ref.py check  [--a09 PATH] FILE_OR_DIR...
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from typing import List, Optional, Tuple

DEFINE = re.compile(r"^; -D ([A-Za-z][A-Za-z0-9_.]*)=(\S+)\s*$")


def collect_sources(paths: List[str]) -> List[str]:
    sources = []
    for path in paths:
        if os.path.isdir(path):
            sources.extend(os.path.join(path, name) for name in sorted(os.listdir(path))
                           if name.endswith(".asm"))
        else:
            sources.append(path)
    return sources


def default_a09() -> Optional[str]:
    """a09 1.68 by its own name, so that a link to another version can't change the reference."""
    return shutil.which("a09-1_68") or shutil.which("a09")


def defines(source: str) -> List[Tuple[str, str]]:
    """The "; -D NAME=VALUE" lines of a source."""
    found = []
    with open(source, encoding="latin-1") as f:
        for line in f:
            m = DEFINE.match(line.rstrip("\r\n"))
            if m:
                found.append((m.group(1), m.group(2)))
    return found


def build(a09: str, source: str, workdir: str) -> Tuple[Optional[bytes], str, Optional[str]]:
    """Assemble a source with a09; return its S-records, what it printed, and an error."""
    name = os.path.basename(source)
    shutil.copy(source, os.path.join(workdir, name))
    args = [a09, "-Sout.s19", "-oNOW"]
    defs = defines(source)
    if defs:
        with open(os.path.join(workdir, "defines.asm"), "w") as f:
            for sym, value in defs:
                f.write(f"{sym:<16}EQU     {value}\n")
        args.append("defines.asm")
    args.append(name)
    srec = os.path.join(workdir, "out.s19")
    if os.path.exists(srec):
        os.remove(srec)
    proc = subprocess.run(args, cwd=workdir, capture_output=True, text=True)
    printed = (proc.stdout + proc.stderr).rstrip()
    if proc.returncode != 0 or re.search(r"\berror\b", printed, re.I):
        return None, printed, f"a09 reports errors (exit status {proc.returncode})\n{printed}"
    if not os.path.exists(srec):
        return None, printed, "a09 wrote no S-records"
    with open(srec, "rb") as f:
        return f.read(), printed, None


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Generate and check the expected S-records of the tests compared with a09.")
    parser.add_argument("command", choices=("check", "update"))
    parser.add_argument("paths", nargs="+", help="NAME.asm files or directories containing them")
    parser.add_argument("--a09", default=default_a09(),
                        help="the a09 executable (default: a09-1_68 on PATH, else a09)")
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()

    if not args.a09:
        parser.error("a09 not found; use --a09 PATH")
    sources = collect_sources(args.paths)
    if not sources:
        print("no sources found", file=sys.stderr)
        return 2

    failed = changed = 0
    with tempfile.TemporaryDirectory() as workdir:
        for source in sources:
            records, printed, err = build(args.a09, source, workdir)
            if err is not None:
                print(f"{source}: {err}", file=sys.stderr)
                failed += 1
                continue
            if printed and args.verbose:
                print(f"{source}: a09 says:\n{printed}")
            expected_path = os.path.splitext(source)[0] + ".s19"
            expected = None
            if os.path.exists(expected_path):
                with open(expected_path, "rb") as f:
                    expected = f.read()
            if args.command == "update":
                if expected != records:
                    with open(expected_path, "wb") as f:
                        f.write(records)
                    changed += 1
                    print(f"{expected_path}: {'written' if expected is None else 'changed'}")
                elif args.verbose:
                    print(f"{expected_path}: unchanged")
            elif expected is None:
                print(f"{expected_path}: missing", file=sys.stderr)
                failed += 1
            elif expected != records:
                print(f"{expected_path}: differs from a09's", file=sys.stderr)
                failed += 1
            elif args.verbose:
                print(f"{expected_path}: ok")

    if args.command == "update":
        print(f"{changed} of {len(sources)} file(s) written; {failed} failure(s)")
    else:
        print(f"{len(sources) - failed} of {len(sources)} file(s) agree with a09")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
