import { strict as assert } from 'node:assert';
import { test } from 'node:test';
import { isLinkerConfig } from '../src/detect';

test('a configuration starting with a section', () => {
    assert.ok(isLinkerConfig('MEMORY {\n    ROM: start = $E000, size = $2000;\n}\n'));
    assert.ok(isLinkerConfig('segments{ CODE: load = ROM; }'));
    assert.ok(isLinkerConfig('Features\n{\n}\n'));
});

test('comments and blank lines before the first section', () => {
    assert.ok(isLinkerConfig('# The board\'s memory\r\n\r\n# more\nFILES { %O: format = srec; }'));
    assert.ok(isLinkerConfig('\t  # a comment\n  SYMBOLS {\n}'));
});

test('other files', () => {
    assert.ok(!isLinkerConfig(''));
    assert.ok(!isLinkerConfig('[section]\nkey = value\n'));
    assert.ok(!isLinkerConfig('memory = 512\n'));
    assert.ok(!isLinkerConfig('# MEMORY {\n'));
    assert.ok(!isLinkerConfig('name: MEMORY {\n'));
    assert.ok(!isLinkerConfig('MEMORY\n'));
});

test('only the start of a file is read', () => {
    assert.ok(!isLinkerConfig('#'.repeat(5000) + '\nMEMORY {}'));
});

test('many comments, quickly', () => {
    assert.ok(isLinkerConfig('#\n'.repeat(1000) + 'MEMORY {}'));
    assert.ok(!isLinkerConfig('# #'.repeat(1000)));
});
