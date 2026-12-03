// The help's data (out/data.json, made by npm run build) and the text
// made from it.

import { strict as assert } from 'node:assert';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import {
    attributeHover, Data, keyword, keywordHover, mnemonic, mnemonicHover, sectionHover, symbolHover,
} from '../src/help';
import { scan } from '../src/source';

const data = JSON.parse(readFileSync(join(__dirname, '..', 'data.json'), 'utf8')) as Data;
const words = JSON.parse(readFileSync(join(__dirname, '..', '..', 'syntaxes', 'words.json'), 'utf8'));

test('every keyword and mnemonic has help', () => {
    for (const key of ['directives', 'blocks', 'conditionals', 'functions', 'variables', 'operators', 'unsupported']) {
        for (const w of words[key]) {
            assert.ok(keyword(data, '.' + w), `no help for .${w}`);
        }
    }
    for (const key of ['mnemonics6809', 'mnemonics6309']) {
        for (const w of words[key]) {
            assert.ok(mnemonic(data, w)?.description, `no help for ${w}`);
            assert.equal(mnemonic(data, w)?.cpu, key.slice(-4));
        }
    }
});

test('a directive', () => {
    const align = keyword(data, '.ALIGN')!;
    assert.equal(align.form, '.align n[, fill]');
    const text = keywordHover(align);
    assert.ok(text.startsWith('```ca69\n.align n[, fill]\n```\n\nPads with'), text);
    // Links to the manual's other chapters are their text.
    assert.ok(text.includes('See *Segments*.'), text);
    assert.deepEqual(keyword(data, '.endproc'), keyword(data, '.proc'));
    assert.equal(keyword(data, 'align'), undefined);
});

test('operators and words not supported', () => {
    assert.equal(keyword(data, '.bitor')?.doc, 'The operator `|`: bitwise or.');
    assert.match(keyword(data, '.zeropage')!.doc, /^Not supported: .*`\.segment "ZEROPAGE": direct`\.$/);
});

test('a mnemonic', () => {
    const text = mnemonicHover('LDD', mnemonic(data, 'LDD')!);
    assert.ok(text.startsWith('**ldd** — Load D from memory\n\n| Mode | Opcode |'), text);
    assert.ok(text.includes('| immediate (16 bits) | `CC` |'), text);
    assert.ok(text.includes('| extended | `FC` |'), text);
    const ldq = mnemonicHover('ldq', mnemonic(data, 'ldq')!);
    assert.ok(ldq.includes('*(6309 only)*') && ldq.includes('| immediate (32 bits) | `CD` |')
        && ldq.includes('| direct | `10 DC` |'), ldq);
    const tfm = mnemonicHover('tfm', mnemonic(data, 'tfm')!);
    assert.ok(tfm.includes('| r0+,r1+ | `11 38` |') && tfm.includes('| r0,r1+ | `11 3B` |'), tfm);
    assert.ok(mnemonicHover('bne', mnemonic(data, 'bne')!).includes('| relative (8 bits) | `26` |'));
});

test('a symbol', () => {
    const src = scan('start:  lda #1   ; go\n');
    assert.equal(symbolHover(src.file.symbols[0], src.lines[0], 'lib/x.s'),
        'label in `lib/x.s`, line 1\n\n```ca69\nstart:  lda #1   ; go\n```');
});

test('configurations', () => {
    assert.match(sectionHover(data, 'segments')!, /^\*\*SEGMENTS\*\*\n\nEach entry places a segment/);
    const type = attributeHover(data, 'SEGMENTS', 'TYPE')!;
    assert.ok(type.startsWith('**type**, in SEGMENTS\n\n`ro` (read-only)'), type);
    assert.ok(type.endsWith('Values: `ro`, `rw`, `bss`'), type);
    assert.ok(!attributeHover(data, 'SEGMENTS', 'run')!.includes('below'));
    assert.ok(attributeHover(data, 'FILES', 'format')!.includes('`flex`'));
    assert.equal(attributeHover(data, 'MEMORY', 'load'), undefined);
});
