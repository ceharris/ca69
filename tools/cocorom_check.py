#!/usr/bin/env python3
"""Acceptance check of the a09 dialect: the CoCo's ROMs from coco_roms.

Milestone 11 is done when this passes (docs/PLAN.md, "The a09 dialect
(milestone 11)"). The sources, from the "Unravelled" books, are in
github.com/tomctomc/coco_roms, which has no license (the code is
Microsoft's and Tandy's), so nothing of it is in this repository: this
developer check reads a checkout beside it, outside ctest.

Each build reads the sources a09 would read for a ROM as one source,
with the versions as a09's -D gives them: cocodefs.asm (the memory
map), then bas.asm (Color BASIC), extbas.asm (Extended BASIC) and
disk.asm or supbas.asm as the ROM needs them, the ROMs below it at
version 2.0, as the Makefile builds them against version 2.0's symbols.
A build is made two ways:

  tr69      tr69 --dialect a09 -D ... on the files, then ca69;
  ca69      ca69 --dialect a09 -D ... on the files written end to end
            as one, without the END that is the last line of bas.asm,
            which would end the whole source there.

Each way is linked with a configuration for ROM images, which this
writes from the one the translation writes: each ROM a memory area of
its own size, filled, written as a binary file. The image is then
compared with its original's SHA-1, as the Makefile has it (MAME's,
and for the CoCo 3's parts, the parts of MAME's images). The CoCo 3's
32K images are a second link of the same object: Extended BASIC 2.0,
Color BASIC 2.0 and Super Extended BASIC in one memory area, $8000 to
$FFFF.

    tools/cocorom_check.py [--build DIR] [--roms DIR] [--out DIR]
                           [-v] [BUILD...]

The builds are bas10, bas11, bas12, bas13, extbas10, extbas11, disk10,
disk11, coco3 and coco3p (the last two make bas20, extbas20, supbas20
or supbas20p, and coco3 or coco3p): 14 images. With no BUILD named,
all run. --build is the ca69 build tree (default: build); --roms is
the coco_roms checkout (default: ../coco_roms); --out keeps each
image that matches, as tr69's way makes it, as NAME.rom in DIR (for
XRoar, say). -v shows each command. Exits 0 if every image matches.
"""

import argparse
import hashlib
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
from typing import Dict, List, NamedTuple, Optional, Tuple

ROOT = pathlib.Path(__file__).resolve().parents[1]

# Each ROM's SHA-1, from coco_roms' Makefile.
SHA1 = {
    "bas10": "1f08455cd48ce6a06132aea15c4778f264e19539",
    "bas11": "cecb7c24ff1e0ab5836e4a7a8eb1b8e01f1fded3",
    "bas12": "0f14dc46c647510eb0b7bd3f53e33da07907d04f",
    "bas13": "28b92bebe35fa4f026a084416d6ea3b1552b63d3",
    "bas20": "09015df53738be4ae9e50a84f26a19b8582c05ff",
    "extbas10": "8aa58f2eb3e8bcfd5470e3e35e2b359e9a72848e",
    "extbas11": "ad927fb4f30746d820cb8b860ebb585e7f095dea",
    "extbas20": "d322cbd9f959bdc5f2cba7baac37071450946b5e",
    "disk10": "04115be3f97952b9d9310b52f806d04f80b40d03",
    "disk11": "10bdc5aa2d7d7f205f67b47b19003a4bd89defd1",
    "supbas20": "9a05652fd80ab87219102800fe6a44a4ecacd8c3",
    "supbas20p": "1953f7c33f0588ac975212d8ec3c6faee4ebad39",
    "coco3": "e0d82953fb6fd03768604933df1ce8bc51fc427d",
    "coco3p": "631e383068b1f52a8f419f4114b69501b21cf379",
}


class Rom(NamedTuple):
    name: str
    start: int
    size: int


class Build(NamedTuple):
    files: List[str]
    defines: List[Tuple[str, int]]
    roms: List[Rom]          # the ROMs this build writes, each on its own
    whole: Optional[Rom]     # and the CoCo 3's, all of them as one image


def color(v: int) -> Rom:
    return Rom(f"bas{v}", 0xA000, 0x2000)


def extended(v: int) -> Rom:
    return Rom(f"extbas{v}", 0x8000, 0x2000)


def coco3(pal: int) -> Build:
    suffix = "p" if pal else ""
    return Build(["cocodefs.asm", "bas.asm", "extbas.asm", "supbas.asm"],
                 [("VERBAS", 20), ("VEREXTBAS", 20), ("COCOPAL", pal)],
                 [color(20), extended(20), Rom(f"supbas20{suffix}", 0xC000, 0x4000)],
                 Rom(f"coco3{suffix}", 0x8000, 0x8000))


BUILDS: Dict[str, Build] = {}
for v in (10, 11, 12, 13):
    BUILDS[f"bas{v}"] = Build(["cocodefs.asm", "bas.asm"], [("VERBAS", v)], [color(v)], None)
for v in (10, 11):
    BUILDS[f"extbas{v}"] = Build(["cocodefs.asm", "bas.asm", "extbas.asm"],
                                 [("VERBAS", 20), ("VEREXTBAS", v)], [extended(v)], None)
for v in (10, 11):
    BUILDS[f"disk{v}"] = Build(["cocodefs.asm", "bas.asm", "extbas.asm", "disk.asm"],
                               [("VERBAS", 20), ("VEREXTBAS", 20), ("VERDISK", v)],
                               [Rom(f"disk{v}", 0xC000, 0x2000)], None)
BUILDS["coco3"] = coco3(0)
BUILDS["coco3p"] = coco3(1)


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

    def run(self, cmd: List, cwd: pathlib.Path) -> None:
        line = " ".join(str(c) for c in cmd)
        if self.verbose:
            print(f"  {line}")
        result = subprocess.run([str(c) for c in cmd], cwd=cwd, capture_output=True)
        if result.returncode != 0:
            raise Failed(f"{line} failed:\n"
                         + result.stderr.decode(errors="replace") + result.stdout.decode(errors="replace"))


def rom_config(translated: str, roms: List[Rom], whole: Optional[str]) -> str:
    """A configuration for ROM images, from the one the translation wrote.

    Each of the translation's segments that makes bytes (an ORG block of
    code) goes to the ROM at its address, or to no file if no ROM is
    there; with whole, all the ROMs are one memory area, written as the
    image whole.rom.
    """
    starts: Dict[str, int] = {}
    segments: List[Tuple[str, str, str]] = []
    section = ""
    for line in translated.splitlines():
        m = re.match(r"\s*(MEMORY|SEGMENTS|FILES)\s*\{", line)
        if m:
            section = m.group(1)
            continue
        if section == "MEMORY":
            m = re.match(r"\s*(\w+):\s*start\s*=\s*\$([0-9A-Fa-f]+)", line)
            if m:
                starts[m.group(1)] = int(m.group(2), 16)
        elif section == "SEGMENTS":
            m = re.match(r"\s*(\w+):\s*load\s*=\s*(\w+),\s*type\s*=\s*(\w+);", line)
            if m:
                segments.append((m.group(1), m.group(2), m.group(3)))
    if not segments:
        raise Failed("no segments in the translation's linker configuration")

    by_start = {rom.start: rom for rom in roms}
    memory = []
    placed = []
    if whole:
        first = min(rom.start for rom in roms)
        size = sum(rom.size for rom in roms)
        memory.append(f'    ROM: start = ${first:04X}, size = ${size:X}, file = "{whole}.rom", fill = yes;')
    found = set()
    # In address order, so that the whole image's segments follow each other.
    for seg, mem, kind in sorted(segments, key=lambda s: starts[s[1]]):
        start = starts[mem]
        rom = by_start.get(start) if kind != "bss" else None
        if rom is None:
            memory.append(f'    {seg}: start = ${start:04X}, size = ${0x10000 - start:X}, file = "";')
            placed.append(f"    {seg}: load = {seg}, type = {kind};")
        else:
            if rom.name in found:
                raise Failed(f"two segments at ${start:04X}, the address of {rom.name}")
            found.add(rom.name)
            area = "ROM" if whole else rom.name.upper()
            if not whole:
                memory.append(f'    {area}: start = ${start:04X}, size = ${rom.size:X}, '
                              f'file = "{rom.name}.rom", fill = yes;')
            placed.append(f"    {seg}: load = {area}, type = {kind};")
    missing = [rom.name for rom in roms if rom.name not in found]
    if missing:
        raise Failed(f"no segment at the address of {', '.join(missing)}")
    return ("# ROM images, written by cocorom_check.py\n"
            "MEMORY {\n" + "\n".join(memory) + "\n}\n"
            "SEGMENTS {\n" + "\n".join(placed) + "\n}\n")


def check_image(path: pathlib.Path, name: str, size: int) -> None:
    data = path.read_bytes()
    if len(data) != size:
        raise Failed(f"{name}.rom is {len(data)} bytes, not {size}")
    digest = hashlib.sha1(data).hexdigest()
    if digest != SHA1[name]:
        raise Failed(f"{name}.rom's SHA-1 is {digest}, not {SHA1[name]}")


def without_end(text: bytes) -> bytes:
    """A source without its END, when that is its last line but blank ones,
    so that the next file read after it goes on (an END ends its own file
    when tr69 reads several, but the whole source when read as one)."""
    lines = text.splitlines(keepends=True)
    while lines and not lines[-1].strip():
        lines.pop()
    if lines and lines[-1][:1].isspace() and lines[-1].split()[:1] in ([b"END"], [b"end"]):
        lines.pop()
    return b"".join(lines)


def run_build(tools: Tools, roms_dir: pathlib.Path, build: Build, work: pathlib.Path,
              out: Optional[pathlib.Path]) -> List[str]:
    """Both ways of making the build's images; the names of those checked."""
    defines = []
    for name, value in build.defines:
        defines += ["-D", f"{name}={value}"]
    sources = [roms_dir / f for f in build.files]
    for src in sources:
        if not src.exists():
            raise Failed(f"{src} not found (name the coco_roms checkout with --roms)")
    with open(work / "all.asm", "wb") as f:
        for i, src in enumerate(sources):
            f.write(without_end(src.read_bytes()) if i < len(sources) - 1 else src.read_bytes())

    made = []
    for how in ("tr69", "ca69"):
        dest = work / how
        dest.mkdir()
        if how == "tr69":
            tools.run([tools.tr69, "--dialect", "a09", *defines, "-o", "rom.s",
                       "--ld-config", "tr.cfg", *sources], dest)
            tools.run([tools.ca69, "rom.s", "-o", "rom.o"], dest)
        else:
            tools.run([tools.ca69, "--dialect", "a09", *defines, "--ld-config", "tr.cfg",
                       "-o", "rom.o", work / "all.asm"], dest)
        translated = (dest / "tr.cfg").read_text()
        links = [(build.roms, None)]
        if build.whole:
            links.append(([build.whole], build.whole.name))
        for i, (roms, whole) in enumerate(links):
            cfg = dest / f"rom{i}.cfg"
            cfg.write_text(rom_config(translated, build.roms, whole))
            tools.run([tools.ld69, "--config", cfg.name, "rom.o"], dest)
            for rom in roms:
                try:
                    check_image(dest / f"{rom.name}.rom", rom.name, rom.size)
                except Failed as e:
                    raise Failed(f"through {how}: {e}")
                if how == "tr69":
                    made.append(rom.name)
                    if out:
                        shutil.copy(dest / f"{rom.name}.rom", out / f"{rom.name}.rom")
    return made


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("builds", nargs="*", metavar="BUILD", help=", ".join(BUILDS))
    parser.add_argument("--build", default=str(ROOT / "build"))
    parser.add_argument("--roms", default=str(ROOT.parent / "coco_roms"))
    parser.add_argument("--out", default=None)
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()
    for b in args.builds:
        if b not in BUILDS:
            parser.error(f"no build '{b}' (there are {', '.join(BUILDS)})")
    names = args.builds or list(BUILDS)

    try:
        tools = Tools(pathlib.Path(args.build).resolve(), args.verbose)
    except Failed as e:
        print(f"cocorom_check.py: {e}", file=sys.stderr)
        return 1
    roms_dir = pathlib.Path(args.roms).resolve()
    out = pathlib.Path(args.out).resolve() if args.out else None
    if out:
        out.mkdir(parents=True, exist_ok=True)
    failed = 0
    images = set()
    for name in names:
        with tempfile.TemporaryDirectory() as tmp:
            try:
                made = run_build(tools, roms_dir, BUILDS[name], pathlib.Path(tmp), out)
                images.update(made)
                print(f"{name}: ok: {', '.join(made)}, both ways")
            except Failed as e:
                failed += 1
                print(f"{name}: FAILED: {e}")
    if not failed:
        print(f"all {len(images)} images match their SHA-1s")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
