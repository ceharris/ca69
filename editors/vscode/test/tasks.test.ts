import { strict as assert } from 'node:assert';
import { join } from 'node:path';
import { test } from 'node:test';
import { cl69Args, cl69Command, detectedTasks, taskName } from '../src/tasks';

test('the command', () => {
    assert.equal(cl69Command(''), 'cl69');
    assert.equal(cl69Command('', 'win32'), 'cl69.exe');
    assert.equal(cl69Command('/opt/ca69/bin', 'darwin'), join('/opt/ca69/bin', 'cl69'));
});

test('arguments', () => {
    assert.deepEqual(cl69Args({ type: 'cl69', file: 'src/main.s' }, []), ['-c', 'src/main.s']);
    assert.deepEqual(cl69Args({ type: 'cl69', file: 'main.s', config: 'board.cfg', args: ['-o', 'rom.bin'] },
        ['--cpu', '6309']), ['-C', 'board.cfg', '-o', 'rom.bin', '--cpu', '6309', 'main.s']);
    assert.deepEqual(cl69Args({ type: 'cl69', file: 'main.s', absolute: true, args: ['-o', 'main.s19'] }, ['-g']),
        ['-A', '-o', 'main.s19', '-g', 'main.s']);
    assert.deepEqual(cl69Args({ type: 'cl69', file: 'main.s', config: 'board.cfg', absolute: true }, []),
        ['-A', '-C', 'board.cfg', 'main.s']);
    assert.deepEqual(cl69Args({ type: 'cl69', file: 'main.s', absolute: false }, []), ['-c', 'main.s']);
});

test('detected tasks and their names', () => {
    const tasks = detectedTasks('src/main.s', ['z.ld69', 'cfg/board.cfg']);
    assert.deepEqual(tasks.map(taskName), [
        'assemble src/main.s', 'build src/main.s with cfg/board.cfg', 'build src/main.s with z.ld69',
    ]);
    assert.deepEqual(tasks[1], { type: 'cl69', file: 'src/main.s', config: 'cfg/board.cfg' });
});

test('the absolute task, for a source with .org', () => {
    const tasks = detectedTasks('rom.s', ['board.cfg'], true);
    assert.deepEqual(tasks.map(taskName), [
        'assemble rom.s', 'build rom.s by its .org blocks', 'build rom.s with board.cfg',
    ]);
    assert.deepEqual(tasks[1], { type: 'cl69', file: 'rom.s', absolute: true });
    assert.equal(taskName({ type: 'cl69', file: 'rom.s', config: 'board.cfg', absolute: true }),
        'build rom.s by its .org blocks with board.cfg');
});
