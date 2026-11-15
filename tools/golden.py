#!/usr/bin/env python3
"""Generate and check golden instruction-encoding files with lwasm.

Golden files (tests/golden/*.gold) record the bytes each test instruction
must assemble to. The format is described in tests/golden/README.md and is
also read by tests/support/golden.c; keep the two readers in sync.

This is a developer tool: the build and the regular test suite never run it.

    golden.py update [--lwasm PATH] FILE_OR_DIR...
    golden.py check  [--lwasm PATH] FILE_OR_DIR...
"""

import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from typing import List, Optional, Tuple

MAX_BYTES = 16
MARKER_RE = re.compile(r"(?<!\S)=([>!])(?=\s|$)")
NUMBER_RE = re.compile(r"\$[0-9A-Fa-f]+|[0-9]+")
BYTE_RE = re.compile(r"[0-9A-Fa-f]{2}")

# An expectation is either the string "error" or a tuple of byte values.
Expectation = object


@dataclass
class Entry:
    path: str
    index: int  # 0-based line index in the file
    cpu: str
    org: int
    setdp: Optional[int]
    equs: Tuple[Tuple[str, str], ...]
    insn: str
    kind: str  # "pending", "expect" or "override"
    expected: Optional[Expectation] = None
    comment: Optional[str] = None
    result: Optional[Expectation] = None
    lwasm_output: str = ""

    @property
    def lineno(self) -> int:
        return self.index + 1

    def where(self) -> str:
        return f"{self.path}:{self.lineno}: {self.insn}"


@dataclass
class GoldenFile:
    path: str
    lines: List[str]
    entries: List[Entry] = field(default_factory=list)


class ParseError(Exception):
    pass


def parse_number(text: str, maximum: int) -> Optional[int]:
    if not NUMBER_RE.fullmatch(text):
        return None
    value = int(text[1:], 16) if text.startswith("$") else int(text, 10)
    return value if value <= maximum else None


def format_expectation(exp: Expectation) -> str:
    if exp == "error":
        return "error"
    return " ".join(f"{b:02x}" for b in exp)


def parse_expectation(text: str, kind: str) -> Tuple[Expectation, Optional[str]]:
    comment = None
    if "#" in text:
        text, comment = text.split("#", 1)
        comment = comment.strip()
    text = text.strip()
    if kind == "override" and not comment:
        raise ParseError("'=!' override needs a '# reason' comment")
    if text == "error":
        return "error", comment
    if not text:
        raise ParseError("missing expected bytes")
    values = []
    for tok in text.split():
        if not BYTE_RE.fullmatch(tok):
            raise ParseError(f"expected a two-digit hex byte: '{tok}'")
        values.append(int(tok, 16))
    if len(values) > MAX_BYTES:
        raise ParseError("too many expected bytes")
    return tuple(values), comment


def parse_file(path: str) -> Tuple[GoldenFile, List[str]]:
    with open(path, encoding="utf-8") as f:
        lines = f.read().split("\n")
    gf = GoldenFile(path, lines)
    errors = []
    cpu, org, setdp = "6809", 0x1000, None
    equs: List[Tuple[str, str]] = []

    for index, raw in enumerate(lines):
        line = raw.strip()
        try:
            if not line or line.startswith("#"):
                continue
            if line.startswith("@"):
                words = line[1:].split()
                if not words:
                    raise ParseError("malformed directive")
                name, args = words[0], words[1:]
                if name == "cpu" and len(args) == 1:
                    if args[0] not in ("6809", "6309"):
                        raise ParseError(f"unknown cpu: '{args[0]}'")
                    cpu = args[0]
                elif name == "org" and len(args) == 1:
                    value = parse_number(args[0], 0xFFFF)
                    if value is None:
                        raise ParseError(f"bad @org address: '{args[0]}'")
                    org = value
                elif name == "setdp" and len(args) == 1:
                    if args[0] == "none":
                        setdp = None
                    else:
                        value = parse_number(args[0], 0xFF)
                        if value is None:
                            raise ParseError(f"bad @setdp page: '{args[0]}'")
                        setdp = value
                elif name == "equ" and len(args) == 2:
                    if parse_number(args[1], 0xFFFF) is None:
                        raise ParseError(f"bad @equ value: '{args[1]}'")
                    equs.append((args[0], args[1]))
                else:
                    raise ParseError(f"unknown or malformed directive: '{name}'")
                continue

            entry = Entry(path, index, cpu, org, setdp, tuple(equs), line, "pending")
            m = MARKER_RE.search(line)
            if m:
                entry.kind = "expect" if m.group(1) == ">" else "override"
                entry.insn = line[: m.start()].strip()
                if not entry.insn:
                    raise ParseError("missing instruction")
                entry.expected, entry.comment = parse_expectation(line[m.end():], entry.kind)
            gf.entries.append(entry)
        except ParseError as e:
            errors.append(f"{path}:{index + 1}: {e}")
    return gf, errors


def lwasm_source(entry: Entry) -> str:
    out = [f"{name}\tequ\t{value}" for name, value in entry.equs]
    out.append(f"\torg\t${entry.org:04X}")
    if entry.setdp is not None:
        out.append(f"\tsetdp\t${entry.setdp:02X}")
    out.append(f"\t{entry.insn}")
    return "\n".join(out) + "\n"


def assemble(lwasm: str, entry: Entry) -> None:
    """Assemble one entry with lwasm, storing the result on the entry."""
    with tempfile.TemporaryDirectory(prefix="golden-") as tmp:
        src = os.path.join(tmp, "t.asm")
        out = os.path.join(tmp, "t.bin")
        with open(src, "w", encoding="utf-8") as f:
            f.write(lwasm_source(entry))
        cpu_flag = "--6809" if entry.cpu == "6809" else "--6309"
        proc = subprocess.run(
            [lwasm, cpu_flag, "--format=raw", "-o", out, src],
            capture_output=True, text=True)
        entry.lwasm_output = (proc.stdout + proc.stderr).strip()
        if proc.returncode != 0:
            entry.result = "error"
            return
        with open(out, "rb") as f:
            data = f.read()
        entry.result = tuple(data) if data else None


def collect_paths(args: List[str]) -> List[str]:
    paths = []
    for arg in args:
        if os.path.isdir(arg):
            paths.extend(sorted(
                os.path.join(arg, name) for name in os.listdir(arg)
                if name.endswith(".gold")))
        else:
            paths.append(arg)
    return paths


def write_entry_line(entry: Entry, exp: Expectation) -> str:
    marker = "=>" if entry.kind != "override" else "=!"
    line = f"{entry.insn:<23} {marker} {format_expectation(exp)}"
    if entry.comment:
        line += f"  # {entry.comment}"
    return line


def report_no_bytes(entry: Entry) -> None:
    print(f"{entry.where()}: lwasm produced no bytes", file=sys.stderr)


def cmd_check(files: List[GoldenFile], verbose: bool) -> int:
    problems = 0
    for gf in files:
        for e in gf.entries:
            if e.result is None:
                report_no_bytes(e)
                problems += 1
            elif e.kind == "pending":
                print(f"{e.where()}: no expectation recorded "
                      f"(lwasm gives {format_expectation(e.result)})")
                problems += 1
            elif e.kind == "expect" and e.result != e.expected:
                print(f"{e.where()}: lwasm gives {format_expectation(e.result)}, "
                      f"file says {format_expectation(e.expected)}")
                if verbose and e.lwasm_output:
                    print(f"    lwasm: {e.lwasm_output}")
                problems += 1
            elif e.kind == "override" and e.result == e.expected:
                print(f"{e.where()}: note: lwasm now agrees with this override; "
                      f"it can be changed to '=>'")
            elif e.kind == "override" and verbose:
                print(f"{e.where()}: override kept: lwasm gives "
                      f"{format_expectation(e.result)}")
    total = sum(len(gf.entries) for gf in files)
    print(f"checked {total} entries in {len(files)} file(s): {problems} problem(s)")
    return 1 if problems else 0


def cmd_update(files: List[GoldenFile], verbose: bool) -> int:
    filled = changed = failed = 0
    for gf in files:
        modified = False
        for e in gf.entries:
            if e.result is None:
                report_no_bytes(e)
                failed += 1
                continue
            if e.kind == "override":
                if e.result == e.expected:
                    print(f"{e.where()}: note: lwasm now agrees with this override; "
                          f"it can be changed to '=>'")
                continue
            if e.kind == "expect" and e.result == e.expected:
                continue
            if e.kind == "pending":
                filled += 1
            else:
                changed += 1
                print(f"{e.where()}: changed from {format_expectation(e.expected)} "
                      f"to {format_expectation(e.result)}")
            if verbose and e.result == "error" and e.lwasm_output:
                print(f"{e.where()}: lwasm: {e.lwasm_output}")
            gf.lines[e.index] = write_entry_line(e, e.result)
            modified = True
        if modified:
            with open(gf.path, "w", encoding="utf-8") as f:
                f.write("\n".join(gf.lines))
    print(f"filled {filled}, changed {changed} expectation(s); {failed} failure(s)")
    return 1 if failed else 0


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Generate and check golden instruction-encoding files with lwasm.")
    parser.add_argument("command", choices=("check", "update"))
    parser.add_argument("paths", nargs="+", help=".gold files or directories containing them")
    parser.add_argument("--lwasm", default=shutil.which("lwasm"),
                        help="path to lwasm (default: found on PATH)")
    parser.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 1)
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()

    if not args.lwasm:
        parser.error("lwasm not found; use --lwasm PATH")

    files, errors = [], []
    for path in collect_paths(args.paths):
        gf, errs = parse_file(path)
        files.append(gf)
        errors.extend(errs)
    if errors:
        for err in errors:
            print(err, file=sys.stderr)
        return 2
    if not files:
        print("no golden files found", file=sys.stderr)
        return 2

    entries = [e for gf in files for e in gf.entries]
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        list(pool.map(lambda e: assemble(args.lwasm, e), entries))

    if args.command == "check":
        return cmd_check(files, args.verbose)
    return cmd_update(files, args.verbose)


if __name__ == "__main__":
    sys.exit(main())
