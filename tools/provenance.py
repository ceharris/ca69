#!/usr/bin/env python3
"""Check that nothing in the repository was copied from the reference sources.

Developer tool, for "Making the repository public" in CLAUDE.md, and for
checking again when material comes in from elsewhere. Python 3 and its
standard library only; the build and the regular test suite never run it.

    provenance.py [-v] [--ref KIND:PATH]... [--no-defaults] [CHECK...]

CHECK is asm, c or prose; all three by default. Each compares this
repository's tracked files with reference sources:

asm    The sources and text of the tests, the manual and the VS Code
       extension's tests, against the legacy sources (ExBasROM.asm,
       coco_roms, flexemu's cputest.txt and the sources on its
       source.dsk, the Mk2's msbasic.s, lwtools' assembly files). Finds
       runs of RUN or more lines whose code is the same once case,
       spacing and colons are normalized, and comments of CMIN or more
       characters found in a reference's comments.

c      The C of src/, tests/ and tools/, against the assemblers' and
       emulators' sources (as9, a09, lwtools, cc65, flexemu, usim).
       Finds runs of identical tokens, runs of identical structure
       (names and literals replaced by placeholders), shared comments,
       and shared string literals.

prose  The Markdown, against cc65's documentation: shared runs of ten
       words.

The references are found where CLAUDE.md's "Reference material" puts
them: reference/ in this checkout, and ../as9, ../coco_roms,
../flexemu, ../mk2, ../lwtools-4.23, ../usim and ../../6502/cc65 beside
it. Those missing are reported and skipped. --ref adds one (KIND being
asm, c or prose; PATH a file or a directory, searched for the kind's
files), such as the stock a09 1.68's source: --ref c:~/Downloads/A09-1.68.
flexemu's source.dsk is read with dsktool, when it is on the PATH.

Known innocent matches are not reported: code runs of one repeated line
(a run of nops), structural runs that repeat a short unit (tables of
{ "name", value } pairs, lists of RUN_TEST calls or of cases), and
string literals shorter
than SMIN characters, which are interfaces kept for compatibility
(cl65's options, ca65's .feature names, cc65's map and debug-file text)
or generic messages ("unterminated string"); --verbose shows those
too. What is reported needs a person's judgment: the exit status is 1
when anything is, 0 when nothing is.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from typing import Dict, Iterable, List, Optional, Set, Tuple

RUN = 4        # asm: consecutive code lines
CMIN = 24      # asm: comment length
EXACT = 40     # c: identical tokens
NORM = 90      # c: identical structure
CCMIN = 30     # c: comment length
SMIN = 32      # c: string literal length reported without --verbose
SLIT = 16      # c: string literal length compared at all
WORDS = 10     # prose: shared words

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

ASM_EXT = ('.asm', '.s', '.txt', '.lines', '.out', '.code', '.inc', '.md', '.cfg', '.lis')
C_EXT = ('.c', '.h', '.cpp', '.cc', '.hpp')
PROSE_EXT = ('.md', '.sgml', '.txt', '.html')

# (kind, path relative to ROOT, description)
DEFAULT_REFS = [
    ('asm', 'reference/ExBasROM.asm', 'Extended BASIC for as9'),
    ('asm', '../coco_roms', "coco_roms' ROM sources"),
    ('asm', '../flexemu/src/tools/cputest.txt', "flexemu's cputest.txt"),
    ('asm', '../mk2/rom/msbasic.s', "the Mk2's msbasic.s"),
    ('asm', '../lwtools-4.23', "lwtools' assembly files"),
    ('c', '../as9', "as9's source"),
    ('c', '../coco_roms/a09.c', "coco_roms' a09"),
    ('c', '../lwtools-4.23', "lwtools' source"),
    ('c', '../../6502/cc65/src', "cc65's source"),
    ('c', '../flexemu/src', "flexemu's source"),
    ('c', '../usim', "usim's source"),
    ('prose', '../../6502/cc65/doc', "cc65's documentation"),
]
FLEX_DISK = '../flexemu/disks/source.dsk'


def files_under(path: str, exts: Tuple[str, ...]) -> List[str]:
    if os.path.isfile(path):
        return [path]
    found = []
    for top, dirs, names in os.walk(path):
        dirs[:] = sorted(d for d in dirs if not d.startswith('.') and d != 'node_modules')
        found.extend(os.path.join(top, n) for n in sorted(names) if n.lower().endswith(exts))
    return found


def tracked(prefixes: Iterable[str], exts: Tuple[str, ...]) -> List[str]:
    out = subprocess.run(['git', '-C', ROOT, 'ls-files', '--', *prefixes],
                         check=True, capture_output=True, text=True).stdout
    return [os.path.join(ROOT, p) for p in out.split('\n') if p.lower().endswith(exts)]


def read_text(path: str) -> str:
    with open(path, 'rb') as f:
        return f.read().decode('latin-1').replace('\r', '')


def rel(path: str) -> str:
    try:
        r = os.path.relpath(path, ROOT)
    except ValueError:
        return path
    return path if r.startswith('../../..') else r


# --- asm ------------------------------------------------------------------

def norm_comment(text: str) -> str:
    return re.sub(r'[^a-z0-9]+', ' ', text.lower()).strip()


def split_line(line: str) -> Tuple[str, str]:
    """A line's code and comment, both normalized."""
    s = line.rstrip()
    st = s.lstrip()
    if not st:
        return '', ''
    if st[0] in '*;':
        return '', norm_comment(st[1:])
    code, comment, quoted = [], '', False
    for i, c in enumerate(s):
        if quoted:
            code.append(c)
            quoted = c != '"'
        elif c == '"':
            code.append(c)
            quoted = True
        elif c == ';':
            comment = s[i + 1:]
            break
        else:
            code.append(c)
    text = ''.join(code)
    fields = text.split()
    # Legacy sources: what follows label, operation and operand is comment.
    keep = 2 if text[:1].isspace() else 3
    if len(fields) > keep:
        comment = ' '.join(fields[keep:]) + ' ' + comment
        fields = fields[:keep]
    return ' '.join(f.lower().rstrip(':') for f in fields).lstrip('.'), norm_comment(comment)


def asm_lines(path: str) -> Tuple[List[Tuple[str, int]], List[Tuple[str, int]]]:
    codes, comments = [], []
    for n, line in enumerate(read_text(path).split('\n'), 1):
        code, comment = split_line(line)
        if code:
            codes.append((code, n))
        if len(comment) >= CMIN:
            comments.append((comment, n))
    return codes, comments


def check_asm(refs: List[str], targets: List[str], verbose: bool) -> int:
    windows: Dict[Tuple[str, ...], str] = {}
    ref_comments: Dict[str, str] = {}
    for r in refs:
        codes, comments = asm_lines(r)
        for i in range(len(codes) - RUN + 1):
            windows.setdefault(tuple(c for c, _ in codes[i:i + RUN]), f'{rel(r)}:{codes[i][1]}')
        for c, n in comments:
            ref_comments.setdefault(c, f'{rel(r)}:{n}')
    found = 0
    for t in targets:
        codes, comments = asm_lines(t)

        def key(i: int) -> Tuple[str, ...]:
            return tuple(c for c, _ in codes[i:i + RUN])

        i = 0
        while i <= len(codes) - RUN:
            if key(i) not in windows:
                i += 1
                continue
            j = i + 1
            while j <= len(codes) - RUN and key(j) in windows:
                j += 1
            run = codes[i:j + RUN - 1]
            innocent = len({c for c, _ in run}) < 2
            if verbose or not innocent:
                found += not innocent
                note = ' (one repeated line; not counted)' if innocent else ''
                print(f'asm code: {rel(t)}:{run[0][1]}-{run[-1][1]} ({len(run)} lines)'
                      f' ~ {windows[key(i)]}{note}')
                for c, _ in run[:12]:
                    print(f'    {c}')
            i = j + RUN - 1
        for c, n in comments:
            if c in ref_comments:
                found += 1
                print(f'asm comment: {rel(t)}:{n} "{c}" ~ {ref_comments[c]}')
    return found


# --- c --------------------------------------------------------------------

C_TOKEN = re.compile(r'''
    (?P<comment>/\*.*?\*/|//[^\n]*)
  | (?P<str>"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')
  | (?P<pp>^[ \t]*\#[^\n]*)
  | (?P<id>[A-Za-z_]\w*)
  | (?P<num>\d[\w.]*)
  | (?P<op>->|\+\+|--|<<=|>>=|<<|>>|<=|>=|==|!=|&&|\|\||::|[-+*/%&|^!~<>=?:;,.(){}\[\]])
''', re.S | re.M | re.X)

C_KEYWORDS = set('''auto break case char const continue default do double else enum
extern float for goto if int long register return short signed sizeof static
struct switch typedef union unsigned void volatile while bool true false NULL
size_t uint8_t uint16_t uint32_t int32_t'''.split())

# A structural run with no more distinct REPEAT_N-grams than a third of
# its tokens repeats a short unit: a table of { "name", value } pairs, a list of
# RUN_TEST(name); calls, or of case LIT: x = ID; break;. Copied logic
# has nearly as many as it has tokens.
REPEAT_N = 8

Token = Tuple[str, str, int]   # text, normalized, line


def c_lex(path: str) -> Tuple[List[Token], List[Tuple[str, int]], Set[str]]:
    text = read_text(path)
    tokens: List[Token] = []
    comments, strings = [], set()
    line, pos = 1, 0
    for m in C_TOKEN.finditer(text):
        line += text.count('\n', pos, m.start())
        pos = m.start()
        kind, v = m.lastgroup, m.group()
        if kind == 'comment':
            c = norm_comment(v)
            if len(c) >= CCMIN:
                comments.append((c, line))
        elif kind != 'pp':
            if kind == 'str' and v[0] == '"' and len(v) - 2 >= SLIT:
                strings.add(re.sub(r'\s+', ' ', v[1:-1].lower().strip()))
            if kind == 'id':
                n = v if v in C_KEYWORDS else 'ID'
            elif kind in ('num', 'str'):
                n = 'LIT'
            else:
                n = v
            tokens.append((v, n, line))
    return tokens, comments, strings


def c_index(refs: Dict[str, List[Token]], k: int, field: int) -> Dict[int, str]:
    idx: Dict[int, str] = {}
    for r, tokens in refs.items():
        for i in range(len(tokens) - k + 1):
            idx.setdefault(hash(tuple(t[field] for t in tokens[i:i + k])), f'{rel(r)}:{tokens[i][2]}')
    return idx


def c_scan(name: str, tokens: List[Token], idx: Dict[int, str], k: int, field: int,
           label: str, verbose: bool) -> int:
    def matches(i: int) -> bool:
        return hash(tuple(t[field] for t in tokens[i:i + k])) in idx

    def repetitive(run: List[Token]) -> bool:
        grams = {tuple(t[1] for t in run[n:n + REPEAT_N]) for n in range(len(run) - REPEAT_N + 1)}
        return len(grams) * 3 <= len(run)

    found, i = 0, 0
    while i <= len(tokens) - k:
        if not matches(i):
            i += 1
            continue
        j = i + 1
        while j <= len(tokens) - k and matches(j):
            j += 1
        run = tokens[i:j + k - 1]
        innocent = field == 1 and repetitive(run)
        if verbose or not innocent:
            found += not innocent
            src = idx[hash(tuple(t[field] for t in tokens[i:i + k]))]
            note = ' (repetitive; not counted)' if innocent else ''
            print(f'c {label}: {rel(name)}:{run[0][2]}-{run[-1][2]} ({len(run)} tokens) ~ {src}{note}')
            print('    ' + ' '.join(t[0] for t in run)[:300])
        i = j + k - 1
    return found


def check_c(refs: List[str], targets: List[str], verbose: bool) -> int:
    ref_tokens: Dict[str, List[Token]] = {}
    ref_comments: Dict[str, str] = {}
    ref_strings: Dict[str, str] = {}
    for r in refs:
        tokens, comments, strings = c_lex(r)
        ref_tokens[r] = tokens
        for c, n in comments:
            ref_comments.setdefault(c, f'{rel(r)}:{n}')
        for s in strings:
            ref_strings.setdefault(s, rel(r))
    exact = c_index(ref_tokens, EXACT, 0)
    norm = c_index(ref_tokens, NORM, 1)
    found = 0
    for t in targets:
        tokens, comments, strings = c_lex(t)
        found += c_scan(t, tokens, exact, EXACT, 0, 'tokens', verbose)
        found += c_scan(t, tokens, norm, NORM, 1, 'structure', verbose)
        for c, n in comments:
            if c in ref_comments:
                found += 1
                print(f'c comment: {rel(t)}:{n} "{c[:120]}" ~ {ref_comments[c]}')
        for s in sorted(strings):
            if s in ref_strings and (verbose or len(s) >= SMIN):
                found += len(s) >= SMIN
                note = '' if len(s) >= SMIN else ' (short; not counted)'
                print(f'c string: {rel(t)} "{s}" ~ {ref_strings[s]}{note}')
    return found


# --- prose ----------------------------------------------------------------

def words(path: str) -> List[str]:
    text = re.sub(r'<[^>]+>|`|\*|&[a-z]+;', ' ', read_text(path))
    return re.findall(r"[a-z0-9']+", text.lower())


def check_prose(refs: List[str], targets: List[str], verbose: bool) -> int:
    shingles: Dict[Tuple[str, ...], str] = {}
    for r in refs:
        w = words(r)
        for i in range(len(w) - WORDS + 1):
            shingles.setdefault(tuple(w[i:i + WORDS]), rel(r))
    found = 0
    for t in targets:
        w = words(t)
        i = 0
        while i <= len(w) - WORDS:
            if tuple(w[i:i + WORDS]) not in shingles:
                i += 1
                continue
            j = i + 1
            while j <= len(w) - WORDS and tuple(w[j:j + WORDS]) in shingles:
                j += 1
            found += 1
            print(f'prose: {rel(t)} "{" ".join(w[i:j + WORDS - 1])[:200]}"'
                  f' ~ {shingles[tuple(w[i:i + WORDS])]}')
            i = j + WORDS - 1
    return found


# --- main -----------------------------------------------------------------

EXTS = {'asm': ASM_EXT, 'c': C_EXT, 'prose': PROSE_EXT}
TARGETS = {
    'asm': (['tests', 'docs/manual', 'editors/vscode/test'], ASM_EXT),
    'c': (['src', 'tests', 'tools'], C_EXT),
    'prose': (['.'], ('.md',)),
}


def flex_disk(tmp: str) -> Optional[str]:
    disk = os.path.normpath(os.path.join(ROOT, FLEX_DISK))
    if not os.path.isfile(disk) or not shutil.which('dsktool'):
        return None
    out = os.path.join(tmp, 'source.dsk')
    os.mkdir(out)
    r = subprocess.run(['dsktool', '-x', disk, '-d', out, '-y'], capture_output=True)
    return out if r.returncode == 0 else None


def main() -> int:
    ap = argparse.ArgumentParser(
        description=__doc__.split('\n\n')[0],
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog='\n\n'.join(__doc__.split('\n\n')[2:]))
    ap.add_argument('checks', nargs='*', metavar='CHECK',
                    help='asm, c or prose (default: all three)')
    ap.add_argument('--ref', action='append', default=[], metavar='KIND:PATH',
                    help='another reference: a file or directory of KIND (asm, c or prose)')
    ap.add_argument('--no-defaults', action='store_true',
                    help='use only the references given with --ref')
    ap.add_argument('-v', '--verbose', action='store_true',
                    help="show the matches that aren't counted too")
    args = ap.parse_args()
    checks = args.checks or ['asm', 'c', 'prose']
    for c in checks:
        if c not in EXTS:
            ap.error(f'unknown check {c!r}: expected asm, c or prose')

    refs: Dict[str, List[str]] = {'asm': [], 'c': [], 'prose': []}
    missing = []
    for spec in args.ref:
        kind, _, path = spec.partition(':')
        path = os.path.expanduser(path)
        if kind not in refs or not os.path.exists(path):
            ap.error(f'--ref {spec}: expected asm, c or prose, then an existing path')
        refs[kind] += files_under(path, EXTS[kind])

    with tempfile.TemporaryDirectory() as tmp:
        if not args.no_defaults:
            for kind, path, desc in DEFAULT_REFS:
                full = os.path.normpath(os.path.join(ROOT, path))
                if os.path.exists(full):
                    refs[kind] += files_under(full, EXTS[kind])
                elif kind in checks:
                    missing.append(f'{desc} ({path})')
            if 'asm' in checks:
                disk = flex_disk(tmp)
                if disk:
                    refs['asm'] += files_under(disk, ('.asm', '.txt', '.lis'))
                else:
                    missing.append(f"flexemu's source.dsk ({FLEX_DISK}, with dsktool)")
        for m in missing:
            print(f'not found, skipped: {m}', file=sys.stderr)

        found = 0
        for kind in checks:
            prefixes, exts = TARGETS[kind]
            targets = tracked(prefixes, exts)
            if not refs[kind]:
                print(f'{kind}: no references', file=sys.stderr)
                continue
            print(f'== {kind}: {len(targets)} files against {len(refs[kind])} references',
                  file=sys.stderr)
            fn = {'asm': check_asm, 'c': check_c, 'prose': check_prose}[kind]
            found += fn(refs[kind], targets, args.verbose)
    print(f'{found} match{"" if found == 1 else "es"} to look at', file=sys.stderr)
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
