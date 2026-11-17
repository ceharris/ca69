#!/usr/bin/env python3
"""Check that ld69's output runs on an emulated SB 6809 Mk2 (milestone 4).

Assembles the Mk2 ROM (tests/link/mk2) and hello.s with ca69, links the
ROM and the program as Intel HEX with ld69, and runs the ROM in mk2emu.
It types the monitor's H command (load Intel HEX) and the program's
Intel HEX, then 1000K (call $1000), and checks that the monitor took
every record, and that the program prints its message and returns to the
monitor.

    tools/mk2emu/check.py [--build DIR] [--emu PATH] [-v]

--build is the ca69 build tree (default: build), --emu the mk2emu binary
(default: tools/mk2emu/mk2emu; see README.md for building it). -v prints
what the Mk2 printed. Exits 0 if the check passes.
"""

import argparse
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
MK2 = ROOT / "tests" / "link" / "mk2"
MODULES = ["monitor", "acia", "stdio", "vectors", "registers"]
MESSAGE = b"Hello from ca69 and ld69!"


def run(cmd, cwd):
    result = subprocess.run(cmd, cwd=cwd, capture_output=True)
    if result.returncode != 0:
        sys.stderr.write(result.stderr.decode(errors="replace"))
        sys.exit(f"check.py: failed: {' '.join(str(c) for c in cmd)}")
    return result.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build", default=str(ROOT / "build"))
    parser.add_argument("--emu", default=str(ROOT / "tools" / "mk2emu" / "mk2emu"))
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()

    build = pathlib.Path(args.build).resolve()
    ca69 = build / "src" / "ca69" / "ca69"
    ld69 = build / "src" / "ld69" / "ld69"
    emu = pathlib.Path(args.emu).resolve()
    for tool in (ca69, ld69, emu):
        if not tool.exists():
            sys.exit(f"check.py: {tool} not found")

    with tempfile.TemporaryDirectory() as tmp:
        work = pathlib.Path(tmp)
        for f in MK2.iterdir():
            if f.suffix in (".s", ".cfg") or f.name == "msbasic.bin":
                shutil.copy(f, work)
        for m in MODULES:
            run([ca69, f"{m}.s"], work)
        run([ld69, "--config", "mk2-ihex.cfg", "-o", "rom.hex"] + [f"{m}.o" for m in MODULES], work)
        run([ca69, "hello.s"], work)
        run([ld69, "--config", "hello.cfg", "-o", "hello.hex", "hello.o"], work)
        program = (work / "hello.hex").read_bytes()
        (work / "input").write_bytes(b"H\r" + program + b"1000K\r")
        out = run([emu, "-i", "input", "rom.hex"], work)

    if args.verbose:
        sys.stdout.write(out.decode(errors="replace"))
        sys.stdout.write("\n")
    checks = [
        (b"SB 6809 Mk2 Monitor" in out, "the ROM didn't start (no banner)"),
        (b"syntax error" not in out and b"bad checksum" not in out,
         "the monitor rejected a record of the program"),
        (b"\r\n0000> 1000K" in out, "the monitor's H command didn't end at the end record"),
        (MESSAGE in out, "the program's message wasn't printed"),
        (out.endswith(b"1000> "), "the monitor's prompt didn't come back after the program"),
    ]
    for ok, why in checks:
        if not ok:
            sys.exit(f"check.py: FAILED: {why} (run with -v to see the output)")
    print("check.py: passed: ld69's ROM and program run on the emulated Mk2")


if __name__ == "__main__":
    main()
