#!/usr/bin/env python3
"""Generate and check the expected S-records of the tests compared with as9.

Each test in tests/as9 is a source for as9, the Motorola freeware 6809
assembler, NAME.asm. This tool assembles each with as9 and writes the
S-records as9 makes as NAME.s19 (update), or compares them with NAME.s19
(check). ctest translates the same sources with tr69, assembles and links
them with ca69 and ld69, and compares the result with NAME.s19 as memory.
tests/as9/README.md describes the tests.

A source as9 reports errors in fails; its warnings (such as "Value
truncated", which some tests are about) are shown with --verbose.

This is a developer tool: the build and the regular test suite never run it.

    as9ref.py update [--as9 PATH] FILE_OR_DIR...
    as9ref.py check  [--as9 PATH] FILE_OR_DIR...
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from typing import List, Optional, Tuple

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def collect_sources(paths: List[str]) -> List[str]:
    sources = []
    for path in paths:
        if os.path.isdir(path):
            sources.extend(os.path.join(path, name) for name in sorted(os.listdir(path))
                           if name.endswith(".asm"))
        else:
            sources.append(path)
    return sources


def default_as9() -> Optional[str]:
    found = shutil.which("as9")
    if found:
        return found
    beside = os.path.join(os.path.dirname(REPO), "as9", "as9")
    return beside if os.path.exists(beside) else None


def build(as9: str, source: str, workdir: str) -> Tuple[Optional[bytes], str, Optional[str]]:
    """Assemble a source with as9; return its S-records, what it printed, and an error."""
    name = os.path.basename(source)
    # as9 names its output after its first argument, up to the first '.',
    # in the current directory.
    shutil.copy(source, os.path.join(workdir, name))
    stem = name.split(".")[0]
    srec = os.path.join(workdir, stem + ".s19")
    if os.path.exists(srec):
        os.remove(srec)
    proc = subprocess.run([as9, name, "-s19", "now"], cwd=workdir, capture_output=True,
                          text=True)
    printed = (proc.stdout + proc.stderr).rstrip()
    if proc.returncode != 0:
        return None, printed, f"as9 reports errors (exit status {proc.returncode})\n{printed}"
    if not os.path.exists(srec):
        return None, printed, "as9 wrote no S-records"
    with open(srec, "rb") as f:
        return f.read(), printed, None


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Generate and check the expected S-records of the tests compared with as9.")
    parser.add_argument("command", choices=("check", "update"))
    parser.add_argument("paths", nargs="+", help="NAME.asm files or directories containing them")
    parser.add_argument("--as9", default=default_as9(),
                        help="the as9 executable (default: found on PATH, or ../as9/as9 "
                             "beside the repository)")
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()

    if not args.as9:
        parser.error("as9 not found; use --as9 PATH")
    sources = collect_sources(args.paths)
    if not sources:
        print("no sources found", file=sys.stderr)
        return 2

    failed = changed = 0
    with tempfile.TemporaryDirectory() as workdir:
        for source in sources:
            records, printed, err = build(args.as9, source, workdir)
            if err is not None:
                print(f"{source}: {err}", file=sys.stderr)
                failed += 1
                continue
            if printed and args.verbose:
                print(f"{source}: as9 says:\n{printed}")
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
                print(f"{expected_path}: differs from as9's", file=sys.stderr)
                failed += 1
            elif args.verbose:
                print(f"{expected_path}: ok")

    if args.command == "update":
        print(f"{changed} of {len(sources)} file(s) written; {failed} failure(s)")
    else:
        print(f"{len(sources) - failed} of {len(sources)} file(s) agree with as9")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
