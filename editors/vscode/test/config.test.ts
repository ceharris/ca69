import { strict as assert } from 'node:assert';
import { test } from 'node:test';
import { configAt, configContext, configDefinition, parseConfig } from '../src/config';

const CFG = `# The board
MEMORY {
    ROM: start = $E000, size = $2000, file = %O;
    RAM: start = $0000 size = $8000 file = "";
}
SEGMENTS {
    CODE: load = ROM, type = ro;
    DATA: load = ROM, run = RAM, define = yes;
}
SYMBOLS {
    __STACK__: type = weak, value = $8000;
}
FILES { %O: format = srec; }
`;

// The place of the nth (from 0) occurrence of a word.
function at(word: string, nth = 0): [number, number] {
    const lines = CFG.split('\n');
    let seen = 0;
    for (let line = 0; line < lines.length; line++) {
        for (let col = lines[line].indexOf(word); col >= 0; col = lines[line].indexOf(word, col + 1)) {
            if (seen++ === nth) {
                return [line, col];
            }
        }
    }
    throw new Error(`no ${word} #${nth}`);
}

test('sections, entries and attributes', () => {
    const sections = parseConfig(CFG);
    assert.deepEqual(sections.map((s) => [s.name.text, s.entries.map((e) => e.name.text)]), [
        ['MEMORY', ['ROM', 'RAM']], ['SEGMENTS', ['CODE', 'DATA']], ['SYMBOLS', ['__STACK__']], ['FILES', ['%O']],
    ]);
    const ram = sections[0].entries[1];
    assert.deepEqual(ram.attributes.map((a) => [a.name.text, a.value.map((v) => v.text).join(' ')]),
        [['start', '$0000'], ['size', '$8000'], ['file', '""']]);
    assert.deepEqual([sections[0].endLine, ram.endLine], [4, 3]);
});

test('an incomplete configuration', () => {
    const sections = parseConfig('MEMORY {\n    ROM: start = $E000,\n');
    assert.equal(sections[0].entries[0].attributes[0].value[0].text, '$E000');
    assert.equal(sections[0].endLine, 2);
});

test('what is at a place', () => {
    const sections = parseConfig(CFG);
    assert.equal(configAt(sections, ...at('SEGMENTS'))?.section.name.text, 'SEGMENTS');
    const run = configAt(sections, ...at('run'));
    assert.equal(run?.attribute?.name.text, 'run');
    assert.equal(run?.entry?.name.text, 'DATA');
    assert.equal(configAt(sections, ...at('# The')), undefined);
});

test('a load or run goes to its memory area', () => {
    const sections = parseConfig(CFG);
    assert.equal(configDefinition(sections, ...at('RAM', 1))?.name.line, 3);
    assert.equal(configDefinition(sections, ...at('ROM', 2))?.name.line, 2);
    assert.equal(configDefinition(sections, ...at('ro;')), undefined);
    assert.equal(configDefinition(sections, ...at('ROM', 0)), undefined);
});

test('what completion offers where', () => {
    const ctx = (text: string) => {
        const lines = text.split('\n');
        return configContext(text, lines.length - 1, lines[lines.length - 1].length);
    };
    assert.deepEqual(ctx(''), { kind: 'section' });
    assert.deepEqual(ctx('MEM'), { kind: 'section' });
    assert.deepEqual(ctx('MEMORY {\n}\n'), { kind: 'section' });
    assert.deepEqual(ctx('memory {\n    '), { kind: 'entry', section: 'MEMORY' });
    assert.deepEqual(ctx('MEMORY {\n    ROM: '), { kind: 'attribute', section: 'MEMORY' });
    assert.deepEqual(ctx('MEMORY {\n    ROM: st'), { kind: 'attribute', section: 'MEMORY' });
    assert.deepEqual(ctx('MEMORY {\n    ROM: start = $E000, '), { kind: 'attribute', section: 'MEMORY' });
    assert.deepEqual(ctx('MEMORY {\n    ROM: start = $E000 '), { kind: 'attribute', section: 'MEMORY' });
    assert.deepEqual(ctx('MEMORY {\n    ROM: start = $E000 + '), { kind: 'value', section: 'MEMORY', attribute: 'start' });
    assert.deepEqual(ctx('SEGMENTS {\n    CODE: load = '), { kind: 'value', section: 'SEGMENTS', attribute: 'load' });
    assert.deepEqual(ctx('SEGMENTS {\n    CODE: Type = r'), { kind: 'value', section: 'SEGMENTS', attribute: 'type' });
    assert.deepEqual(ctx('SEGMENTS {\n    CODE: load = ROM;\n    '), { kind: 'entry', section: 'SEGMENTS' });
    assert.deepEqual(ctx('MEMORY {\n    # a com'), { kind: 'none' });
    assert.deepEqual(ctx('MEMORY {\n    ROM: file = "ro'), { kind: 'none' });
});
