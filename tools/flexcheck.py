#!/usr/bin/env python3
"""Milestone 12's acceptance check: flexemu's FLEX sources against ASMB.

flexemu (github.com/aladur/flexemu, checked out beside this repository as
../flexemu) has, on its disk image disks/source.dsk, the sources of FLEX
programs written for ASMB, TSC's 6809 assembler under FLEX, most with the
binary built from them; and src/tools/cputest.txt, a 6809 CPU test (the
same as the disk's CPUTEST.TXT). For each source this tool:

- assembles it with ASMB itself, run in flexemu as tools/asmbref.py runs
  it (a source that ASMB reports errors in is listed, and checked no
  further);
- translates it with tr69 --dialect asmb, assembles the translation with
  ca69 and links it with ld69, with the configuration tr69 writes, to a
  FLEX binary, and compares it with ASMB's, as memory and transfer address
  (image_compare, from the build);
- does the same with ca69 --dialect asmb, in one step;
- reports (without failing) where ASMB's binary differs from the one on
  the disk, which another assembler may have made.

Then it runs ld69's CPUTEST.CMD in flexemu, which must print "All Tests
succeded".

The files from flexemu are read where they are, and nothing of them is
copied into this repository. This is a developer tool: the build and the
regular test suite never run it.

    flexcheck.py [-v] [--build DIR] [--flexemu-src DIR] [--keep DIR] [NAME...]

NAMEs (such as cputest.txt or keytest.asm) check only those sources.
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from typing import List, Optional, Tuple

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import asmbref  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NOT_SOURCES = {"intpag.asm"}  # binary bytes, not a source
SUCCESS = "All Tests succeded"  # sic, as cputest.txt spells it


def run(args: List[str], cwd: str) -> Tuple[bool, str]:
    proc = subprocess.run(args, cwd=cwd, capture_output=True, text=True,
                          timeout=asmbref.TIMEOUT)
    return proc.returncode == 0, proc.stdout + proc.stderr


def first_line(text: str) -> str:
    lines = [line for line in text.splitlines() if line.strip()]
    return lines[0] if lines else ""


class Checker:
    def __init__(self, tools: dict, build: str, workdir: str, verbose: bool):
        self.tools = tools
        self.workdir = workdir
        self.verbose = verbose
        self.bin = {name: os.path.join(build, "src", name, name)
                    for name in ("tr69", "ca69", "ld69")}
        self.bin["image_compare"] = os.path.join(build, "tests", "image_compare")
        for name, path in self.bin.items():
            if not os.access(path, os.X_OK):
                sys.exit(f"flexcheck.py: {path} not found: build the tools first")

    def compare(self, built: str, expected: str, cwd: str) -> Optional[str]:
        ok, out = run([self.bin["image_compare"], built, expected], cwd)
        return None if ok else (out.strip() or "differs")

    def link(self, cfg: str, obj: str, out: str, cwd: str) -> Optional[str]:
        """Link `obj` with `cfg`, with -e __TRANSFER if its comment says so."""
        with open(os.path.join(cwd, cfg)) as f:
            entry = ["-e", "__TRANSFER"] if "-e __TRANSFER" in f.read() else []
        ok, out_text = run([self.bin["ld69"], "--config", cfg] + entry + ["-o", out, obj], cwd)
        return None if ok else f"ld69: {first_line(out_text)}"

    def build_tr69(self, source: str, cwd: str) -> Tuple[Optional[str], Optional[str]]:
        """Translate, assemble and link `source`; the binary, or an error."""
        for args in ([self.bin["tr69"], "--dialect", "asmb", "-o", "t.s",
                      "--ld-config", "t.cfg", source],
                     [self.bin["ca69"], "-o", "t.o", "t.s"]):
            ok, out = run(args, cwd)
            if not ok:
                return None, f"{os.path.basename(args[0])}: {first_line(out)}"
        err = self.link("t.cfg", "t.o", "t.cmd", cwd)
        return (None, err) if err else (os.path.join(cwd, "t.cmd"), None)

    def build_dialect(self, source: str, cwd: str) -> Tuple[Optional[str], Optional[str]]:
        """The same with ca69 --dialect asmb."""
        ok, out = run([self.bin["ca69"], "--dialect", "asmb", "--ld-config", "d.cfg",
                       "-o", "d.o", source], cwd)
        if not ok:
            return None, f"ca69 --dialect: {first_line(out)}"
        err = self.link("d.cfg", "d.o", "d.cmd", cwd)
        return (None, err) if err else (os.path.join(cwd, "d.cmd"), None)

    def check(self, source: str, original: Optional[str]) -> Tuple[str, Optional[str]]:
        """
        Check one source: return ("ok", note), ("asmb", why) when ASMB
        doesn't assemble it, or ("fail", why).
        """
        name = os.path.basename(source)
        cwd = os.path.join(self.workdir, "check")
        shutil.rmtree(cwd, ignore_errors=True)
        os.makedirs(os.path.join(cwd, "asmb"))
        # A directory of its own, so that asmbref copies no other .txt
        # onto the disk; the FLEX name is the file's, less its extension.
        alone = os.path.join(cwd, "src")
        os.mkdir(alone)
        copy = os.path.join(alone, os.path.splitext(name)[0] + ".asm")
        shutil.copy(source, copy)
        expected, printed, err = asmbref.assemble(self.tools, copy,
                                                  os.path.join(cwd, "asmb"), "LSY")
        if err is not None:
            errors = [line for line in printed.splitlines() if "ERROR" in line]
            return "asmb", "; ".join(errors[:2]) or first_line(err)
        asmb = os.path.join(cwd, "asmb.cmd")
        with open(asmb, "wb") as f:
            f.write(expected)
        for label, build in (("tr69", self.build_tr69), ("ca69 --dialect", self.build_dialect)):
            built, err = build(source, cwd)
            if err is None:
                err = self.compare(built, asmb, cwd)
                if err is not None:
                    err = f"{label}: differs from ASMB's binary: {first_line(err)}"
            if err is not None:
                return "fail", err
            if label == "tr69":
                shutil.copy(built, os.path.join(self.workdir, os.path.splitext(name)[0] + ".cmd"))
        note = None
        if original is None:
            note = "no binary on the disk"
        elif self.compare(asmb, original, cwd) is not None:
            note = f"ASMB's binary differs from the disk's {os.path.basename(original)}"
        return "ok", note

    def run_cputest(self, binary: str) -> Optional[str]:
        """Run `binary` as CPUTEST.CMD in flexemu; None if it prints SUCCESS."""
        cwd = os.path.join(self.workdir, "run")
        shutil.rmtree(cwd, ignore_errors=True)
        os.mkdir(cwd)
        shutil.copy(binary, os.path.join(cwd, "cputest.cmd"))
        disk = os.path.join(cwd, "work.dsk")
        for args in ([self.tools["dsktool"], "-f", disk, "-S", "80dsdd", "-y"],
                     [self.tools["dsktool"], "-i", disk, "-y", "cputest.cmd"]):
            ok, out = run(args, cwd)
            if not ok:
                return f"{' '.join(args[:2])} failed: {out}"
        shown, err = asmbref.run_flex(self.tools, cwd, disk, "1.CPUTEST")
        if self.verbose:
            print(shown)
        if err is not None:
            return err
        return None if SUCCESS in shown else f"it didn't print \"{SUCCESS}\":\n{shown}"


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Milestone 12's acceptance check: flexemu's FLEX sources against ASMB.")
    parser.add_argument("names", nargs="*", help="check only these sources (as cputest.txt)")
    parser.add_argument("--build", default=os.path.join(ROOT, "build"),
                        help="the build directory with tr69, ca69, ld69 and image_compare "
                        "(default: build)")
    parser.add_argument("--flexemu-src", default=os.path.join(os.path.dirname(ROOT), "flexemu"),
                        help="flexemu's checkout (default: ../flexemu)")
    parser.add_argument("--flexemu", default=shutil.which("flexemu"),
                        help="the flexemu executable (default: flexemu on PATH)")
    parser.add_argument("--data", help="the directory of flexemu's disks and monitor "
                        "(default: share/flexemu beside flexemu's bin)")
    parser.add_argument("--keep", help="keep ld69's binaries (from tr69's translations) in DIR")
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()

    tools = asmbref.find_tools(parser, args.flexemu, args.data)
    disk = os.path.join(args.flexemu_src, "disks", "source.dsk")
    cputest = os.path.join(args.flexemu_src, "src", "tools", "cputest.txt")
    for path in (disk, cputest):
        if not os.path.exists(path):
            parser.error(f"{path} not found; use --flexemu-src DIR")

    with tempfile.TemporaryDirectory() as workdir:
        files = os.path.join(workdir, "disk")
        os.mkdir(files)
        ok, out = run([tools["dsktool"], "-x", os.path.abspath(disk), "-d", files, "-t", "-y"],
                      workdir)
        if not ok:
            print(f"flexcheck.py: dsktool -x failed: {out}", file=sys.stderr)
            return 2
        entries = sorted(os.listdir(files))
        sources = [os.path.join(files, e) for e in entries
                   if e.endswith((".txt", ".asm")) and e not in NOT_SOURCES]
        # src/tools/cputest.txt is the disk's CPUTEST.TXT; if it ever
        # isn't, check both.
        with open(cputest, "rb") as f, open(os.path.join(files, "cputest.txt"), "rb") as g:
            if f.read() != g.read():
                sources.append(os.path.abspath(cputest))
        if args.names:
            wanted = {n.lower() for n in args.names}
            sources = [s for s in sources if os.path.basename(s).lower() in wanted]
            if not sources:
                parser.error("no such source on the disk")

        checker = Checker(tools, os.path.abspath(args.build), workdir, args.verbose)
        counts = {"ok": 0, "asmb": 0, "fail": 0}
        for source in sources:
            base = os.path.splitext(os.path.basename(source))[0]
            original = next((os.path.join(files, base + ext) for ext in (".cmd", ".sys", ".bin")
                             if base + ext in entries), None)
            result, note = checker.check(source, original)
            counts[result] += 1
            name = os.path.basename(source)
            if result == "fail":
                print(f"{name}: FAILED: {note}", file=sys.stderr)
            elif result == "asmb":
                print(f"{name}: not checked: ASMB doesn't assemble it ({note})")
            elif note or args.verbose:
                print(f"{name}: ok{f' ({note})' if note else ''}")

        print(f"{counts['ok']} of {counts['ok'] + counts['fail']} source(s) that ASMB assembles "
              f"give ASMB's binary, through tr69 and ca69 --dialect; {counts['asmb']} that ASMB "
              f"doesn't assemble not checked")
        failed = counts["fail"] > 0

        built = os.path.join(workdir, "cputest.cmd")
        if os.path.exists(built):
            err = checker.run_cputest(built)
            if err is None:
                print(f"ld69's CPUTEST.CMD runs in flexemu: \"{SUCCESS}\"")
            else:
                print(f"ld69's CPUTEST.CMD: FAILED: {err}", file=sys.stderr)
                failed = True

        if args.keep:
            os.makedirs(args.keep, exist_ok=True)
            for entry in os.listdir(workdir):
                if entry.endswith(".cmd"):
                    shutil.copy(os.path.join(workdir, entry), args.keep)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
