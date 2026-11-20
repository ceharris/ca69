#!/usr/bin/env python3
"""Acceptance checks of tr69 and ca69 --dialect on the two BASIC sources.

Milestone 7 is done when these pass (docs/PLAN.md, "Translating legacy
sources (milestone 7)"). Neither source is in the repository (both are
Microsoft's), so these are developer checks, outside ctest:

  exbasrom  reference/ExBasROM.asm, translated by tr69 and by ca69
            --dialect, assembled and linked, gives the bytes of as9's
            S-records, at as9's addresses (as9 is run on the spot).
  comments  On each statement line of ExBasROM.asm, tr69's comment starts
            where as9's does, as as9's w option reports it, but for
            as9's known imprecisions: after A,X, B,X and D,X its report
            doesn't step over the register, and a closing quote after a
            character, which as9 leaves unread, tr69 takes into the
            operand. Lines are matched through tr69's line map
            (tr69 --dump-lines).
  msbasic   ../mk2/rom/msbasic.s (written for lwasm, with parentheses:
            --dialect-feature parentheses), translated both ways, gives
            msbasic.bin, the $DB00-$FFFF part of lwasm's output; and all
            of msbasic.hex (lwasm's output), when it is there.
  mk2       The SB 6809 Mk2 ROM (tests/link/mk2) built with that
            translation as its BASIC runs it in tools/mk2emu: BASIC
            starts, and a short program gives the right answers.

    tools/tr69check.py [--build DIR] [--as9 PATH] [--exbasrom FILE]
                       [--msbasic FILE] [--emu PATH] [-v] [CHECK...]

With no CHECK named, all four run. --build is the ca69 build tree
(default: build); --as9 is as9 (default: on PATH, or ../as9/as9);
--msbasic is msbasic.s, with msbasic.bin (and msbasic.hex) beside it
(default: ../mk2/rom/msbasic.s); --emu is mk2emu (default:
tools/mk2emu/mk2emu; see its README for building it). -v shows more of
each check: the comment lines that differ, and what the Mk2 printed.
Exits 0 if every check run passes.
"""

import argparse
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
from typing import Dict, List, Optional, Tuple

ROOT = pathlib.Path(__file__).resolve().parents[1]
MK2 = ROOT / "tests" / "link" / "mk2"
MK2_MODULES = ["monitor", "acia", "stdio", "vectors", "registers"]
BASIC_ORG = 0xDB00
CHECKS = ["exbasrom", "comments", "msbasic", "mk2"]

# What is typed on the Mk2, a line at a time, and what BASIC must print.
MK2_INPUT = [
    "DB00J",  # the monitor's jump command, to BASIC's entry
    "PRINT 2+3*4",
    "10 REM TEST",
    '20 A$="HELLO WORLD"',
    '30 IF LEN(A$)=11 THEN PRINT LEFT$(A$,5);MID$(A$,7,5) ELSE PRINT "BAD"',
    "40 READ X:PRINT X*X",
    "50 DATA 12",
    "RUN",
]
MK2_EXPECT = [
    (b"6809 EXTENDED BASIC\r\n(C) 1982 BY MICROSOFT\r\n\r\nOK\r\n", "BASIC didn't start"),
    (b"PRINT 2+3*4\r\n 14 \r\nOK\r\n", "PRINT 2+3*4 didn't print 14"),
    (b"RUN\r\nHELLOWORLD\r\n 144 \r\nOK\r\n", "the program didn't print HELLOWORLD and 144"),
]

Memory = Dict[int, int]


class Failed(Exception):
    pass


class Tools:
    def __init__(self, build: pathlib.Path, verbose: bool):
        self.tr69 = build / "src" / "tr69" / "tr69"
        self.ca69 = build / "src" / "ca69" / "ca69"
        self.ld69 = build / "src" / "ld69" / "ld69"
        self.verbose = verbose
        for tool in (self.tr69, self.ca69, self.ld69):
            if not tool.exists():
                raise Failed(f"{tool} not found (build ca69 first, or name the tree with --build)")

    def run(self, cmd: List, cwd: pathlib.Path) -> bytes:
        result = subprocess.run([str(c) for c in cmd], cwd=cwd, capture_output=True)
        if result.returncode != 0:
            raise Failed(f"{' '.join(str(c) for c in cmd)} failed:\n"
                         + result.stderr.decode(errors="replace") + result.stdout.decode(errors="replace"))
        return result.stdout

    def translate_both(self, source: pathlib.Path, work: pathlib.Path,
                       features: List[str]) -> List[Tuple[str, Memory]]:
        """The memory each way of translating `source` gives: tr69 then ca69,
        and ca69 --dialect, each linked with the configuration it writes."""
        name = source.name
        shutil.copy(source, work / name)
        opts = ["--dialect", "as9"]
        for f in features:
            opts += ["--dialect-feature", f]
        self.run([self.tr69, *opts, "-o", "tr.s", "--ld-config", "tr.cfg", name], work)
        self.run([self.ca69, "tr.s", "-o", "tr.o"], work)
        self.run([self.ld69, "--config", "tr.cfg", "-o", "tr.s19", "tr.o"], work)
        self.run([self.ca69, *opts, "--ld-config", "dia.cfg", name, "-o", "dia.o"], work)
        self.run([self.ld69, "--config", "dia.cfg", "-o", "dia.s19", "dia.o"], work)
        return [("tr69", read_srec(work / "tr.s19")), ("ca69 --dialect", read_srec(work / "dia.s19"))]


def read_srec(path: pathlib.Path) -> Memory:
    mem: Memory = {}
    for line in path.read_text().splitlines():
        line = line.strip()
        if not line.startswith("S1"):
            continue
        n = int(line[2:4], 16)
        addr = int(line[4:8], 16)
        data = bytes.fromhex(line[8:8 + 2 * (n - 3)])
        for i, b in enumerate(data):
            mem[addr + i] = b
    return mem


def read_ihex(path: pathlib.Path) -> Memory:
    mem: Memory = {}
    for line in path.read_text().splitlines():
        line = line.strip()
        if not line.startswith(":") or line[7:9] != "00":
            continue
        n = int(line[1:3], 16)
        addr = int(line[3:7], 16)
        for i, b in enumerate(bytes.fromhex(line[9:9 + 2 * n])):
            mem[addr + i] = b
    return mem


def differences(got: Memory, want: Memory) -> List[str]:
    """Where two memories differ, as text (at most a few)."""
    out = []
    for addr in sorted(set(got) | set(want)):
        g, w = got.get(addr), want.get(addr)
        if g != w:
            show = lambda v: "--" if v is None else f"{v:02X}"
            out.append(f"${addr:04X}: {show(g)}, expected {show(w)}")
    return out


def compare(what: str, got: Memory, want: Memory) -> None:
    diff = differences(got, want)
    if diff:
        raise Failed(f"{what}: {len(diff)} bytes differ; the first:\n  " + "\n  ".join(diff[:10]))


def run_as9(as9: str, source: pathlib.Path, work: pathlib.Path) -> Tuple[Memory, bytes]:
    """as9's S-records for `source`, and what its w option printed."""
    # as9 names its output after its first argument, up to the first '.'.
    shutil.copy(source, work / "as9src.asm")
    result = subprocess.run([as9, "as9src.asm", "-s19", "w"], cwd=work, capture_output=True)
    # An error is "LINE: ERROR message" (comments can say ERROR too).
    errors = [l for l in result.stdout.decode("latin-1").splitlines()
              if re.match(r"(\S+,)?\d+: ERROR ", l)]
    if result.returncode != 0 or errors:
        raise Failed(f"as9 reports errors in {source}:\n  " + "\n  ".join(errors[:10]))
    return read_srec(work / "as9src.s19"), result.stdout


def check_exbasrom(tools: Tools, as9: str, source: pathlib.Path, work: pathlib.Path) -> str:
    want, _ = run_as9(as9, source, work)
    for how, got in tools.translate_both(source, work, []):
        compare(f"{source.name} through {how}", got, want)
    return f"{len(want)} bytes, as as9 makes them, both ways"


# The comment check.

def as9_comments(printed: bytes) -> Dict[int, bytes]:
    """For each line as9's w option reports, the text it takes as comment."""
    found: Dict[int, bytes] = {}
    rest: Optional[bytes] = None
    for line in printed.split(b"\n"):
        if line.startswith(b"<<<") and line.rstrip(b"\r").endswith(b">>>"):
            rest = line.rstrip(b"\r")[3:-3]
        elif b": Warning --- Comment doesnot start with comment symbol" in line and rest is not None:
            found[int(line.split(b":")[0])] = rest
            rest = None
    return found


def tr69_comment(text: bytes) -> Optional[bytes]:
    """The comment of a translated line, from its ';': outside strings and
    the character constants tr69 writes ('c'), or None."""
    i = 0
    while i < len(text):
        c = text[i:i + 1]
        if c == b'"':
            end = text.find(b'"', i + 1)
            i = len(text) if end < 0 else end + 1
        elif c == b"'" and text[i + 2:i + 3] == b"'":
            i += 3
        elif c == b";":
            return text[i:]
        else:
            i += 1
    return None


def is_statement(line: bytes) -> bool:
    return line.strip() != b"" and line[:1] not in (b"*", b";")


ACC_OFFSETS = (b"A,", b"B,", b"D,")


def check_comments(tools: Tools, as9: str, source: pathlib.Path, work: pathlib.Path) -> str:
    _, printed = run_as9(as9, source, work)
    reported = as9_comments(printed)
    shutil.copy(source, work / source.name)
    dump = tools.run([tools.tr69, "--dialect", "as9", "--dump-lines", source.name], work)
    translated: Dict[int, List[bytes]] = {}
    prefix = source.name.encode() + b":"
    for line in dump.split(b"\n"):
        where, _, text = line.partition(b"\t")
        if where.startswith(prefix):
            translated.setdefault(int(where[len(prefix):]), []).append(text)

    lines = [l.rstrip(b"\r") for l in source.read_bytes().split(b"\n")]
    problems = []
    statements = same = accumulator = quote = 0
    for n, orig in enumerate(lines, 1):
        if not is_statement(orig):
            continue
        statements += 1
        orig = orig.rstrip(b" \t")
        # Where tr69's comment starts in the original, if it has one.
        tr_at = None
        for text in translated.get(n, []):
            c = tr69_comment(text)
            if c is None:
                continue
            body = c if orig.endswith(c) else c[2:] if c.startswith(b"; ") else None
            if body is None or not orig.endswith(body):
                problems.append(f"{n}: tr69's comment isn't the original's text: {c!r}")
                tr_at = -1
            else:
                tr_at = len(orig) - len(body)
            break
        if tr_at == -1:
            continue
        # Where as9's starts; it doesn't report a comment that starts with ';'.
        rest = reported.get(n)
        if rest is not None:
            rest = rest.rstrip(b" \t")
            if not orig.endswith(rest):
                problems.append(f"{n}: as9's comment isn't on the line: {rest!r}")
                continue
            as9_at: Optional[int] = len(orig) - len(rest)
        elif tr_at is not None and orig[tr_at:tr_at + 1] == b";":
            as9_at = tr_at
        else:
            as9_at = None

        # What lies between where as9's comment starts and tr69's (the end
        # of the line, if tr69 has none).
        between = None
        if as9_at is not None and as9_at < (len(orig) if tr_at is None else tr_at):
            between = orig[as9_at:tr_at].strip()
        if as9_at == tr_at:
            same += 1
        elif (between is not None and orig[as9_at - 2:as9_at].upper() in ACC_OFFSETS
              and between.upper() in (b"X", b"Y", b"U", b"S")):
            accumulator += 1  # as9's report doesn't step over the register
        elif between == b"'" and orig[as9_at - 2:as9_at - 1] == b"'":
            quote += 1  # a closing quote, which tr69 takes into the operand
        else:
            show = lambda at: "none" if at is None else f"column {at + 1}"
            problems.append(f"{n}: as9's comment starts at {show(as9_at)}, tr69's at "
                            f"{show(tr_at)}: {orig.decode('latin-1')}")
    if problems:
        detail = problems if tools.verbose else problems[:10]
        raise Failed(f"{len(problems)} of {statements} statement lines differ:\n  "
                     + "\n  ".join(detail))
    return (f"{statements} statement lines: {same} the same, {accumulator} after an "
            f"accumulator offset, {quote} after a closing quote")


def check_msbasic(tools: Tools, source: pathlib.Path, work: pathlib.Path) -> Tuple[str, bytes]:
    """Returns the result and the translation's bytes from $DB00 (for mk2)."""
    binary = source.with_name("msbasic.bin")
    if not binary.exists():
        raise Failed(f"{binary} not found (it is made by lwasm: make -C {source.parent} msbasic.bin)")
    want = binary.read_bytes()
    hexfile = source.with_name("msbasic.hex")
    full = read_ihex(hexfile) if hexfile.exists() else None
    basic = b""
    for how, got in tools.translate_both(source, work, ["parentheses"]):
        upper = {a: b for a, b in got.items() if a >= BASIC_ORG}
        compare(f"{source.name} through {how}, against {binary.name}", upper,
                {BASIC_ORG + i: b for i, b in enumerate(want)})
        if full is not None:
            compare(f"{source.name} through {how}, against {hexfile.name}", got, full)
        basic = bytes(upper[a] for a in sorted(upper))
    also = f", and all {len(full)} of {hexfile.name}" if full is not None else ""
    return f"{len(want)} bytes of {binary.name}{also}, both ways", basic


def check_mk2(tools: Tools, emu: pathlib.Path, basic: bytes, work: pathlib.Path) -> str:
    if not emu.exists():
        raise Failed(f"{emu} not found (see tools/mk2emu/README.md for building it)")
    rom = work / "mk2"
    rom.mkdir()
    for f in MK2.iterdir():
        if f.suffix in (".s", ".cfg"):
            shutil.copy(f, rom)
    (rom / "msbasic.bin").write_bytes(basic)
    for m in MK2_MODULES:
        tools.run([tools.ca69, f"{m}.s"], rom)
    tools.run([tools.ld69, "--config", "mk2-ihex.cfg", "-o", "rom.hex"]
              + [f"{m}.o" for m in MK2_MODULES], rom)
    (rom / "input").write_bytes("".join(line + "\r" for line in MK2_INPUT).encode())
    # BASIC clears the RAM the ACIA's ring buffer is in as it starts, so each
    # line is typed once the Mk2 has been quiet for a while, as at a prompt.
    out = tools.run([emu, "-i", "input", "-q", "2000000", "rom.hex"], rom)
    if tools.verbose:
        sys.stdout.write(out.decode(errors="replace").replace("\r", "") + "\n")
    for text, why in MK2_EXPECT:
        if text not in out:
            raise Failed(why + ("" if tools.verbose else " (run with -v to see what the Mk2 printed)"))
    return "the Mk2 runs the translated BASIC"


def default_as9() -> Optional[str]:
    found = shutil.which("as9")
    if found:
        return found
    beside = ROOT.parent / "as9" / "as9"
    return str(beside) if beside.exists() else None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("checks", nargs="*", metavar="CHECK", help=", ".join(CHECKS))
    parser.add_argument("--build", default=str(ROOT / "build"))
    parser.add_argument("--as9", default=None)
    parser.add_argument("--exbasrom", default=str(ROOT / "reference" / "ExBasROM.asm"))
    parser.add_argument("--msbasic", default=str(ROOT.parent / "mk2" / "rom" / "msbasic.s"))
    parser.add_argument("--emu", default=str(ROOT / "tools" / "mk2emu" / "mk2emu"))
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()
    checks = args.checks or CHECKS
    for c in checks:
        if c not in CHECKS:
            parser.error(f"no check '{c}' (there are {', '.join(CHECKS)})")
    if "mk2" in checks and "msbasic" not in checks:
        checks.append("msbasic")  # mk2 runs its translation
        checks.sort(key=CHECKS.index)

    try:
        tools = Tools(pathlib.Path(args.build).resolve(), args.verbose)
    except Failed as e:
        print(f"tr69check.py: {e}", file=sys.stderr)
        return 1
    as9 = args.as9 or default_as9()
    exbasrom = pathlib.Path(args.exbasrom).resolve()
    msbasic = pathlib.Path(args.msbasic).resolve()
    basic: Optional[bytes] = None
    failed = 0
    for check in checks:
        with tempfile.TemporaryDirectory() as tmp:
            work = pathlib.Path(tmp)
            try:
                if check in ("exbasrom", "comments"):
                    if not as9:
                        raise Failed("as9 not found (name it with --as9)")
                    if not exbasrom.exists():
                        raise Failed(f"{exbasrom} not found")
                if check == "exbasrom":
                    result = check_exbasrom(tools, as9, exbasrom, work)
                elif check == "comments":
                    result = check_comments(tools, as9, exbasrom, work)
                elif check == "msbasic":
                    if not msbasic.exists():
                        raise Failed(f"{msbasic} not found (name it with --msbasic)")
                    result, basic = check_msbasic(tools, msbasic, work)
                else:
                    if basic is None:
                        raise Failed("no translation of msbasic.s to run")
                    result = check_mk2(tools, pathlib.Path(args.emu).resolve(), basic, work)
                print(f"{check}: ok: {result}")
            except Failed as e:
                failed += 1
                print(f"{check}: FAILED: {e}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
