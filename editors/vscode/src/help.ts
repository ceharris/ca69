// The text of the editor help, made from out/data.json (what
// scripts/build-data.mjs takes from the manual and the opcode table).
// Nothing here uses VS Code's API: hovers are Markdown strings.

import type { Symbol, SymbolKind } from './source';

export interface Keyword {
    kind: 'directive' | 'function' | 'operator' | 'unsupported';
    names: string[];
    form: string;
    doc: string;
}

export interface Mnemonic {
    cpu: '6809' | '6309';
    operand: string;
    immSize: number;
    modes: { mode: string; opcode: number[] }[];
    description: string;
}

export interface ConfigSection {
    doc: string;
    attributes: Record<string, { values: string[]; doc: string }>;
}

export interface Data {
    keywords: Record<string, Keyword>;
    mnemonics: Record<string, Mnemonic>;
    config: Record<string, ConfigSection>;
}

// The keyword a word is (`.byte`, in any case), without its dot.
export function keyword(data: Data, word: string): Keyword | undefined {
    const name = word.toLowerCase().replace(/^\./, '');
    return word.startsWith('.') && Object.hasOwn(data.keywords, name) ? data.keywords[name] : undefined;
}

export function mnemonic(data: Data, word: string): Mnemonic | undefined {
    const name = word.toLowerCase();
    return Object.hasOwn(data.mnemonics, name) ? data.mnemonics[name] : undefined;
}

export function keywordHover(k: Keyword): string {
    const out = ['```ca69\n' + (k.form || k.names.join(', ')) + '\n```'];
    if (k.doc) {
        out.push(k.doc);
    }
    return out.join('\n\n');
}

const OPERANDS: Record<string, string> = {
    none: '',
    relative: 'an address to branch to',
    pair: 'two registers, `r0,r1`',
    list: 'a list of registers, `a,b,x`',
    'imm-memory': 'an immediate byte, then a memory operand: `#$3F,4,u`',
    bit: 'a register (`cc`, `a` or `b`), a bit of it, a bit of memory and a direct address: `band a,1,2,$10`',
    tfm: 'two of `d`, `x`, `y`, `u` and `s`, with `+` or `-`',
};

function hex(bytes: number[]): string {
    return bytes.map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');
}

export function mnemonicHover(name: string, m: Mnemonic): string {
    const head = `**${name.toLowerCase()}** — ${m.description}` + (m.cpu === '6309' ? ' *(6309 only)*' : '');
    const out = [head];
    if (OPERANDS[m.operand]) {
        out.push(`Operand: ${OPERANDS[m.operand]}.`);
    }
    const rows = m.modes.map((mode) => {
        const imm = mode.mode === 'immediate' && m.immSize ? ` (${m.immSize * 8} bits)` : '';
        return `| ${mode.mode}${imm} | \`${hex(mode.opcode)}\` |`;
    });
    out.push(['| Mode | Opcode |', '|---|---|', ...rows].join('\n'));
    return out.join('\n\n');
}

export const KIND_NAMES: Record<SymbolKind, string> = {
    label: 'label', constant: 'constant', variable: 'variable (.set)', member: 'member', cheap: 'cheap local',
    proc: '.proc', scope: '.scope', struct: '.struct', union: '.union', enum: '.enum', macro: 'macro',
    parameter: 'parameter', local: '.local', define: '.define', import: 'imported',
};

// A symbol's hover: the line that defines it, and the file it is in
// when that isn't the one being edited.
export function symbolHover(sym: Symbol, line: string, file?: string): string {
    const where = file ? ` in \`${file}\`` : '';
    return `${KIND_NAMES[sym.kind]}${where}, line ${sym.line + 1}\n\n\`\`\`ca69\n${line.trim()}\n\`\`\``;
}

export function sectionHover(data: Data, name: string): string | undefined {
    const section = data.config[name.toUpperCase()];
    return section && `**${name.toUpperCase()}**\n\n${section.doc}`;
}

export function attributeHover(data: Data, section: string, name: string): string | undefined {
    const attr = data.config[section.toUpperCase()]?.attributes[name.toLowerCase()];
    if (!attr) {
        return undefined;
    }
    const values = attr.values.length ? `\n\nValues: ${attr.values.map((v) => `\`${v}\``).join(', ')}` : '';
    return `**${name.toLowerCase()}**, in ${section.toUpperCase()}\n\n${attr.doc}${values}`;
}
