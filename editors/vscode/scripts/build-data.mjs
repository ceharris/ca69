// Makes out/data.json, what the editor help shows, from ca69's own
// sources: the directive reference in the manual
// (docs/manual/src/ca69-directives.md), the opcode table
// (src/common/opcodes.c), the descriptions of the mnemonics
// (data/mnemonics.json) and the chapter on ld69's configuration
// (docs/manual/src/ld69-config.md).

import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const ext = join(here, '..');
const root = join(ext, '..', '..');
const read = (path) => readFileSync(join(root, path), 'utf8').replace(/\r\n/g, '\n');

// Markdown of the manual, for a hover: links become their text (they
// lead to other chapters, which aren't there), "(below)" goes, and
// HTML entities in tables become their characters.
function plain(md) {
    return md
        .replace(/\[([^\]]+)\]\([^)]*\)/g, '*$1*')
        .replace(/\s*\(below\)/g, '')
        .replace(/<code>(.*?)<\/code>/g, '`$1`')
        .replace(/&#124;/g, '|');
}

// The cells of a table row: `| a | b |` gives ['a', 'b'].
function cells(row) {
    return row.trim().replace(/^\||\|$/g, '').split('|').map((c) => c.trim());
}

// The keywords written in a cell or a heading: `.byte`, `.byt`.
function keywordsIn(text) {
    return [...text.matchAll(/`\.([a-z0-9]+)`/g)].map((m) => m[1]);
}

// The sections of a chapter: `## Name` to the next `## `.
function sections(md) {
    const out = new Map();
    for (const part of md.split(/^## /m).slice(1)) {
        const nl = part.indexOf('\n');
        out.set(part.slice(0, nl).trim(), part.slice(nl + 1));
    }
    return out;
}

function directives() {
    const chapter = sections(read('docs/manual/src/ca69-directives.md'));
    const keywords = {};
    for (const [section, kind] of [['Directives', 'directive'], ['Functions', 'function']]) {
        for (const entry of chapter.get(section).split(/^### /m).slice(1)) {
            const nl = entry.indexOf('\n');
            const names = keywordsIn(entry.slice(0, nl));
            const body = plain(entry.slice(nl + 1).trim());
            // A directive's form is its first paragraph, when that is
            // nothing but code: `.align n[, fill]`, or `.if expr` ... [`.else`
            // ...] `.endif`.
            const first = body.split('\n\n')[0];
            const form = /^(?:`[^`]+`|\.\.\.|[[\]\s])+$/.test(first) ? first.replace(/`/g, '') : '';
            const doc = form ? body.slice(first.length).trim() : body;
            for (const name of names) {
                keywords[name] = { kind, names: names.map((n) => '.' + n), form, doc };
            }
        }
    }
    for (const row of chapter.get('Operators').split('\n').filter((l) => l.startsWith('| `.'))) {
        const [word, same, what] = cells(row).map(plain);
        const doc = same ? `The operator ${same}: ${what}.` : `The ${what}.`;
        for (const name of keywordsIn(word)) {
            keywords[name] = { kind: 'operator', names: ['.' + name], form: '', doc };
        }
    }
    for (const row of chapter.get('Not supported').split('\n').filter((l) => l.startsWith('| `.'))) {
        const [words, ca65, ca69] = cells(row).map(plain);
        const names = keywordsIn(words);
        const instead = ca69 === 'none' ? 'ca69 has nothing in its place.' : `In ca69: ${ca69}.`;
        const doc = `Not supported: an error in ca69. In ca65, ${ca65}. ${instead}`;
        for (const name of names) {
            keywords[name] = { kind: 'unsupported', names: names.map((n) => '.' + n), form: '', doc };
        }
    }
    return keywords;
}

// What each macro of the opcode table takes, and the addressing modes
// its arguments give opcodes for.
const MEMORY_MODES = ['immediate', 'direct', 'indexed', 'extended'];
const KINDS = {
    INH: { operand: 'none', modes: ['inherent'] },
    MEM: { operand: 'memory', modes: MEMORY_MODES, sized: true },
    REL8: { operand: 'relative', modes: ['relative (8 bits)'] },
    REL16: { operand: 'relative', modes: ['relative (16 bits)'] },
    PAIR: { operand: 'pair', modes: ['register pair'] },
    LIST: { operand: 'list', modes: ['register list'] },
    IMEM: { operand: 'imm-memory', modes: MEMORY_MODES.slice(1) },
    BIT: { operand: 'bit', modes: ['register bit, direct bit'] },
    TFM: { operand: 'tfm', modes: ['r0+,r1+', 'r0-,r1-', 'r0+,r1', 'r0,r1+'] },
};

function hexBytes(n) {
    return n > 0xff ? [n >> 8, n & 0xff] : [n];
}

function mnemonics() {
    const described = JSON.parse(readFileSync(join(ext, 'data', 'mnemonics.json'), 'utf8'));
    const out = {};
    const table = read('src/common/opcodes.c');
    for (const m of table.matchAll(/^ {4}([A-Z0-9]+?)(_6309)?\("([a-z0-9]+)", ([^)]*)\),$/gm)) {
        const [, macro, is6309, name, rest] = m;
        const kind = KINDS[macro];
        if (!kind) {
            throw new Error(`opcodes.c: unknown macro ${macro} for ${name}`);
        }
        const args = rest.split(',').map((a) => a.trim());
        let immSize = 0;
        if (kind.sized) {
            immSize = Number(args.shift());
        }
        const modes = [];
        if (macro === 'TFM') {
            const base = Number(args[0]);
            kind.modes.forEach((mode, i) => modes.push({ mode, opcode: hexBytes(base + i) }));
        } else {
            args.forEach((a, i) => {
                if (a !== 'NO') {
                    modes.push({ mode: kind.modes[i], opcode: hexBytes(Number(a)) });
                }
            });
        }
        if (!Object.hasOwn(described, name)) {
            throw new Error(`data/mnemonics.json: no description of ${name}`);
        }
        out[name] = {
            cpu: is6309 ? '6309' : '6809',
            operand: kind.operand,
            immSize,
            modes,
            description: described[name],
        };
    }
    if (Object.keys(out).length < 200) {
        throw new Error(`opcodes.c: found only ${Object.keys(out).length} mnemonics`);
    }
    return out;
}

// The sections of ld69's configuration, their attributes, and the
// words each attribute takes. The descriptions are the chapter's.
const CONFIG = {
    MEMORY: {
        start: [], size: [], file: ['%O', '""'], fill: ['yes', 'no'], fillval: [],
        type: ['ro', 'rw'], define: ['yes', 'no'],
    },
    SEGMENTS: {
        load: [], run: [], type: ['ro', 'rw', 'bss'], start: [], offset: [], align: [],
        align_load: [], fillval: [], optional: ['yes', 'no'], define: ['yes', 'no'],
    },
    SYMBOLS: { type: ['export', 'weak', 'import'], value: [], addrsize: ['absolute', 'direct', 'abs'] },
    FEATURES: { default: [] },
    FILES: { format: ['bin', 'binary', 'srec', 'ihex', 'flex'] },
};

function config() {
    const chapter = sections(read('docs/manual/src/ld69-config.md'));
    const out = {};
    for (const [section, attributes] of Object.entries(CONFIG)) {
        const text = chapter.get(section);
        if (text === undefined) {
            throw new Error(`ld69-config.md: no section ${section}`);
        }
        const docs = {};
        for (const row of text.split('\n').filter((l) => l.startsWith('| `'))) {
            const [name, doc] = cells(row);
            docs[name.replace(/`/g, '')] = plain(doc);
        }
        const doc = plain(text.split('\n\n').find((p) => p.trim() && !p.startsWith('```')).trim());
        out[section] = { doc, attributes: {} };
        for (const [name, values] of Object.entries(attributes)) {
            out[section].attributes[name] = { values, doc: docs[name] ?? '' };
        }
    }
    out.FEATURES.attributes.default.doc = 'The default start address, `%S`, of `STARTADDRESS`, when there is no `-S`.';
    out.FILES.attributes.format.doc = 'The file\'s format: `bin` (or `binary`, the default), `srec`, `ihex` or `flex`.';
    return out;
}

const data = { keywords: directives(), mnemonics: mnemonics(), config: config() };
mkdirSync(join(ext, 'out'), { recursive: true });
writeFileSync(join(ext, 'out', 'data.json'), JSON.stringify(data) + '\n');
