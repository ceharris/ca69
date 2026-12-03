#!/usr/bin/env python3
"""Generate and check the expected FLEX binaries of the tests compared with ASMB.

Each test is a source for ASMB, TSC's 6809 assembler under FLEX, NAME.asm.
This tool assembles each with ASMB itself, run in flexemu (the FLEX
emulator, github.com/aladur/flexemu), and writes the FLEX binary ASMB
makes as NAME.cmd (update), or compares it with NAME.cmd (check). ctest
translates the same sources with tr69, assembles and links them with ca69
and ld69 to FLEX binaries, and compares the result with NAME.cmd as memory
and transfer address (image_compare). tests/asmb/README.md describes the
tests.

ASMB is ASEMB.CMD on flexemu's system disk. For each source this tool
makes a FLEX disk image with dsktool, copies the source onto it as
NAME.TXT, runs flexemu in terminal mode with that disk as drive 1 and the
command "ASEMB 1.NAME,1.NAME.CMD,+LSY:EXIT", and copies NAME.CMD off the
disk. flexemu's terminal mode needs a terminal, which `script` gives it.
(A host directory as drive 1 doesn't do: ASMB stops there with "ILLEGAL
FILE CONTROL BLOCK SPECIFIED".) The binary is kept as ASMB wrote it, with
the zeros that fill its last sector.

A source's lines "* -D NAME=TEXT", for NAME A, B or C, give ASMB's
command-line parameters &A, &B and &C (tr69's -D NAME=TEXT), with no blank
or comma in TEXT. The files NAME.txt beside the sources (FLEX's default
extension for LIB) are copied onto the disk with each source, for LIB.

A source ASMB reports errors in fails; what ASMB prints (its error lines,
warnings and counts) is shown with --verbose. "list" prints ASMB's whole
listing of a source, with its symbol table, and writes nothing.

This is a developer tool: the build and the regular test suite never run it.

    asmbref.py update [--flexemu PATH] [--data DIR] FILE_OR_DIR...
    asmbref.py check  [--flexemu PATH] [--data DIR] FILE_OR_DIR...
    asmbref.py list   [--flexemu PATH] [--data DIR] FILE
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from typing import List, Optional, Tuple

ERRORS = re.compile(r"(\d+) ERROR\(S\) DETECTED")
DEFINE = re.compile(r"^\* -D ([ABC])=([^\s,]*)\s*$")
FLEX_NAME = re.compile(r"^[A-Za-z][A-Za-z0-9_-]{0,7}$")
TIMEOUT = 120  # seconds for one assembly


def collect_sources(paths: List[str]) -> List[str]:
    sources = []
    for path in paths:
        if os.path.isdir(path):
            sources.extend(os.path.join(path, name) for name in sorted(os.listdir(path))
                           if name.endswith(".asm"))
        else:
            sources.append(path)
    return sources


def parameters(source: str) -> str:
    """ASMB's command-line parameters from the "* -D NAME=TEXT" lines: "+A,B,C", or ""."""
    values = {}
    with open(source, encoding="latin-1") as f:
        for line in f:
            m = DEFINE.match(line.rstrip("\r\n"))
            if m:
                values[m.group(1)] = m.group(2)
    if not values:
        return ""
    last = max("ABC".index(name) for name in values)
    return ",+" + ",".join(values.get(name, "") for name in "ABC"[:last + 1])


def default_data(flexemu: Optional[str]) -> Optional[str]:
    """flexemu's disks and monitor: PREFIX/share/flexemu beside PREFIX/bin/flexemu."""
    if not flexemu:
        return None
    prefix = os.path.dirname(os.path.dirname(os.path.realpath(flexemu)))
    data = os.path.join(prefix, "share", "flexemu")
    return data if os.path.isdir(data) else None


def run(args: List[str], cwd: str) -> subprocess.CompletedProcess:
    return subprocess.run(args, cwd=cwd, capture_output=True, text=True, timeout=TIMEOUT)


def console_text(raw: bytes) -> str:
    """What flexemu's terminal showed: lines without CRs and control characters."""
    text = raw.decode("latin-1").replace("\r", "\n")
    text = re.sub(r"[\x00-\x08\x0b-\x1f\x7f]", "", text)
    return "\n".join(line.rstrip() for line in text.split("\n") if line.strip())


def run_flex(tools: dict, workdir: str, disk: str, command: str) -> Tuple[str, Optional[str]]:
    """
    Run a FLEX command line in flexemu, with the disk image `disk` as drive
    1, then EXIT; return what flexemu's terminal showed, and an error.
    """
    flexemu = [tools["flexemu"], "-t", "-T", "scroll", "-F", "0.0", "-f", "neumon54.hex",
               "-p", tools["data"], "-0", "system.dsk", "-1", disk, "-C", command + ":EXIT"]
    log = os.path.join(workdir, "console.log")
    if sys.platform == "darwin":
        script = ["script", "-q", log] + flexemu
    else:
        script = ["script", "-q", "-e", "-c", subprocess.list2cmdline(flexemu), log]
    try:
        proc = subprocess.run(script, cwd=workdir, stdin=subprocess.DEVNULL,
                              stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                              timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        return "", f"flexemu didn't finish in {TIMEOUT} seconds"
    with open(log, "rb") as f:
        shown = console_text(f.read())
    if proc.returncode != 0:
        return shown, f"flexemu failed (exit status {proc.returncode})\n{proc.stderr}"
    return shown, None


def find_tools(parser: argparse.ArgumentParser, flexemu: Optional[str],
               data: Optional[str]) -> dict:
    """flexemu, dsktool and flexemu's data directory, or exit with parser's error."""
    if not flexemu:
        parser.error("flexemu not found; use --flexemu PATH")
    tools = {"flexemu": flexemu,
             "dsktool": os.path.join(os.path.dirname(flexemu), "dsktool"),
             "data": data or default_data(flexemu)}
    if not os.path.exists(tools["dsktool"]):
        tools["dsktool"] = shutil.which("dsktool")
    if not tools["dsktool"]:
        parser.error("dsktool (installed with flexemu) not found")
    if not tools["data"] or not os.path.exists(os.path.join(tools["data"], "system.dsk")):
        parser.error("flexemu's system.dsk not found; use --data DIR")
    tools["data"] = os.path.abspath(tools["data"])
    return tools


def assemble(tools: dict, source: str, workdir: str,
             options: str) -> Tuple[Optional[bytes], str, Optional[str]]:
    """
    Assemble a source with ASMB; return the binary (None with +B), what
    flexemu's terminal showed from the command on, and an error.
    """
    base = os.path.splitext(os.path.basename(source))[0]
    if not FLEX_NAME.match(base):
        return None, "", f"'{base}' is not a FLEX file name (a letter, then up to 7 letters, digits, - or _)"
    name = base.upper()
    for entry in os.listdir(workdir):
        path = os.path.join(workdir, entry)
        if os.path.isdir(path):
            shutil.rmtree(path)
        else:
            os.remove(path)
    shutil.copy(source, os.path.join(workdir, name.lower() + ".txt"))
    texts = [name.lower() + ".txt"]
    srcdir = os.path.dirname(source)
    for entry in sorted(os.listdir(srcdir)):
        if entry.endswith(".txt") and FLEX_NAME.match(entry[:-4]) and entry.lower() not in texts:
            shutil.copy(os.path.join(srcdir, entry), os.path.join(workdir, entry.lower()))
            texts.append(entry.lower())
    disk = os.path.join(workdir, "work.dsk")
    for args in ([tools["dsktool"], "-f", disk, "-S", "80dsdd", "-y"],
                 [tools["dsktool"], "-i", disk, "-t", "-y"] + texts):
        proc = run(args, workdir)
        if proc.returncode != 0:
            return None, "", f"{' '.join(args[:2])} failed\n{proc.stdout}{proc.stderr}"
    command = f"ASEMB 1.{name},1.{name}.CMD,+{options}{parameters(source)}"
    shown, err = run_flex(tools, workdir, disk, command)
    start = shown.find("+++ASEMB")
    printed = shown[start:] if start >= 0 else shown
    if err is not None:
        return None, printed, f"{err}\n{printed}"
    m = ERRORS.search(printed)
    if not m:
        return None, printed, f"ASMB didn't finish\n{printed}"
    if m.group(1) != "0":
        return None, printed, f"ASMB reports errors\n{printed}"
    if "B" in options:
        return None, printed, None
    outdir = os.path.join(workdir, "out")
    os.mkdir(outdir)
    proc = run([tools["dsktool"], "-x", disk, "-d", outdir, "-y"], workdir)
    binary = os.path.join(outdir, name.lower() + ".cmd")
    if proc.returncode != 0 or not os.path.exists(binary):
        return None, printed, f"ASMB wrote no binary\n{proc.stdout}{proc.stderr}{printed}"
    with open(binary, "rb") as f:
        return f.read(), printed, None


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Generate and check the expected FLEX binaries of the tests compared with ASMB.")
    parser.add_argument("command", choices=("check", "update", "list"))
    parser.add_argument("paths", nargs="+", help="NAME.asm files or directories containing them")
    parser.add_argument("--flexemu", default=shutil.which("flexemu"),
                        help="the flexemu executable (default: flexemu on PATH)")
    parser.add_argument("--data", help="the directory of flexemu's disks and monitor "
                        "(default: share/flexemu beside flexemu's bin)")
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()

    tools = find_tools(parser, args.flexemu, args.data)
    sources = collect_sources(args.paths)
    if not sources:
        print("no sources found", file=sys.stderr)
        return 2

    failed = changed = 0
    with tempfile.TemporaryDirectory() as workdir:
        if args.command == "list":
            if len(sources) != 1:
                parser.error("list takes one source")
            _, printed, err = assemble(tools, os.path.abspath(sources[0]), workdir, "BY")
            print(printed)
            if err is not None:
                print(f"{sources[0]}: {err.splitlines()[0]}", file=sys.stderr)
                return 1
            return 0
        for source in sources:
            binary, printed, err = assemble(tools, os.path.abspath(source), workdir, "LSY")
            if err is not None:
                print(f"{source}: {err}", file=sys.stderr)
                failed += 1
                continue
            if args.verbose:
                print(f"{source}: ASMB says:\n{printed}")
            expected_path = os.path.splitext(source)[0] + ".cmd"
            expected = None
            if os.path.exists(expected_path):
                with open(expected_path, "rb") as f:
                    expected = f.read()
            if args.command == "update":
                if expected != binary:
                    with open(expected_path, "wb") as f:
                        f.write(binary)
                    changed += 1
                    print(f"{expected_path}: {'written' if expected is None else 'changed'}")
                elif args.verbose:
                    print(f"{expected_path}: unchanged")
            elif expected is None:
                print(f"{expected_path}: missing", file=sys.stderr)
                failed += 1
            elif expected != binary:
                print(f"{expected_path}: differs from ASMB's", file=sys.stderr)
                failed += 1
            elif args.verbose:
                print(f"{expected_path}: ok")

    if args.command == "update":
        print(f"{changed} of {len(sources)} file(s) written; {failed} failure(s)")
    else:
        print(f"{len(sources) - failed} of {len(sources)} file(s) agree with ASMB")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
