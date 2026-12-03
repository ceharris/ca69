import { strict as assert } from 'node:assert';
import { resolve as resolvePath } from 'node:path';
import { test } from 'node:test';
import { nameAt, scan, Source } from '../src/source';
import { definition, findInclude, included, Loader } from '../src/workspace';

// Files in memory, by absolute path.
function loader(files: Record<string, string>): Loader {
    const scanned = new Map<string, Source>();
    return {
        load(file: string) {
            const key = resolvePath(file);
            if (!(key in files)) {
                return undefined;
            }
            if (!scanned.has(key)) {
                scanned.set(key, scan(files[key]));
            }
            return scanned.get(key);
        },
    };
}

const P = (p: string) => resolvePath('/w', p);

test('an include is found beside the file, then beside those around it, then in the directories', () => {
    const files = loader({ [P('a/x.inc')]: '', [P('b/x.inc')]: '', [P('inc/y.inc')]: '', [P('a/y.inc')]: '' });
    assert.equal(findInclude('x.inc', [P('a/main.s')], [P('inc')], files), P('a/x.inc'));
    assert.equal(findInclude('x.inc', [P('a/main.s'), P('c/z.inc')], [], files), P('a/x.inc'));
    assert.equal(findInclude('y.inc', [P('b/main.s')], [P('inc')], files), P('inc/y.inc'));
    assert.equal(findInclude('../a/y.inc', [P('b/main.s')], [], files), P('a/y.inc'));
    assert.equal(findInclude(P('b/x.inc'), [P('a/main.s')], [], files), P('b/x.inc'));
    assert.equal(findInclude('none.inc', [P('a/main.s')], [P('inc')], files), undefined);
});

test('definitions in included files', () => {
    const main = '        .include "defs.inc"\n        lda #WIDTH\n        jsr putc\n        jsr local\nlocal:  rts\n';
    const files = loader({
        [P('main.s')]: main,
        [P('defs.inc')]: '        .include "more/io.inc"\n        .include "defs.inc"\nWIDTH = 40\n',
        [P('more/io.inc')]: '        .global putc\n',
    });
    const src = files.load(P('main.s'))!;
    assert.deepEqual(included(P('main.s'), src, [], files).map((f) => f.file), [P('defs.inc'), P('more/io.inc')]);
    const find = (line: number, word: string) => {
        const found = definition(P('main.s'), src, line, nameAt(src.lines[line], src.lines[line].indexOf(word))!, [],
            files);
        return found && [found.file, found.sym.line, found.sym.kind];
    };
    assert.deepEqual(find(1, 'WIDTH'), [P('defs.inc'), 2, 'constant']);
    assert.deepEqual(find(2, 'putc'), [P('more/io.inc'), 0, 'import']);
    assert.deepEqual(find(3, 'local'), [P('main.s'), 4, 'label']);
    assert.equal(find(1, 'lda'), undefined);
});
