import { strict as assert } from 'node:assert';
import { test } from 'node:test';
import {
    completionContext, exported, nameAt, outline, OutlineNode, resolve, scan, Source, tokenize, visible,
} from '../src/source';

// The manual's example of scopes (docs/manual/examples/ca69/scopes.s).
const SCOPES = `; Two routines with names of their own, and the ACIA's registers.
        .export print, delay

newline = $0A

        .scope  acia
status  = $A000
data    = $A001
        .endscope

        .proc   print           ; X points at a string, ending in 0
@next:  lda     ,x+
        beq     @done
        jsr     putc
        bra     @next
@done:  lda     #newline        ; found in the scope around
        jsr     putc
        rts
putc:   sta     acia::data      ; print::putc
        rts
        .endproc

        .proc   delay           ; B times around the loop
@loop:  decb
        bne     @loop           ; delay's own @loop
        rts
        .endproc

size    = .sizeof(print)        ; the bytes print takes
`;

// Where a name is used: the line and column of the nth (from 0) place
// it is written in the text, as a word.
function at(text: string, word: string, nth = 0): { line: number; col: number } {
    const lines = text.split('\n');
    let seen = 0;
    for (let line = 0; line < lines.length; line++) {
        const s = lines[line];
        for (let col = s.indexOf(word); col >= 0; col = s.indexOf(word, col + 1)) {
            const whole = !/[\w@]/.test(s[col - 1] ?? '') && !/\w/.test(s[col + word.length] ?? '');
            if (whole && seen++ === nth) {
                return { line, col };
            }
        }
    }
    throw new Error(`no ${word} #${nth}`);
}

// The line and kind of what a name written at a place refers to.
function def(src: Source, text: string, word: string, nth: number, part = word.split('::').pop()!) {
    const { line, col } = at(text, word, nth);
    const name = nameAt(src.lines[line], col + word.lastIndexOf(part));
    assert.ok(name, `no name at ${word} #${nth}`);
    const sym = resolve(src, line, name);
    return sym && { line: sym.line, kind: sym.kind };
}

test('tokens', () => {
    const t = tokenize('@loop:  lda  #"a;b", x ; comment');
    assert.deepEqual(t.map((x) => [x.kind, x.text, x.col]), [
        ['name', '@loop', 0], ['punct', ':', 5], ['name', 'lda', 8], ['punct', '#', 13],
        ['string', '"a;b"', 14], ['punct', ',', 19], ['name', 'x', 21],
    ]);
    assert.deepEqual(tokenize("  .BYTE 'x', $1F, %01, sym::x := 3").map((x) => x.text),
        ['.byte', "'x'", ',', '$1F', ',', '%01', ',', 'sym', '::', 'x', ':=', '3']);
});

test('names at a place', () => {
    assert.deepEqual(nameAt('  lda a::b::c', 6), { parts: ['a'], absolute: false, col: 6, length: 1 });
    assert.deepEqual(nameAt('  lda a::b::c', 9), { parts: ['a', 'b'], absolute: false, col: 9, length: 1 });
    assert.deepEqual(nameAt('  lda ::top', 9), { parts: ['top'], absolute: true, col: 8, length: 3 });
    assert.deepEqual(nameAt('  bne @loop', 8)?.parts, ['@loop']);
    assert.equal(nameAt('  lda #1 ; name', 12), undefined);
    assert.equal(nameAt('  .byte "name"', 10), undefined);
});

test('scopes and cheap locals', () => {
    const src = scan(SCOPES);
    assert.deepEqual(def(src, SCOPES, 'putc', 0), { line: 18, kind: 'label' });
    assert.deepEqual(def(src, SCOPES, 'newline', 1), { line: 3, kind: 'constant' });
    assert.deepEqual(def(src, SCOPES, 'acia::data', 0), { line: 7, kind: 'constant' });
    assert.deepEqual(def(src, SCOPES, 'acia::data', 0, 'acia'), { line: 5, kind: 'scope' });
    assert.deepEqual(def(src, SCOPES, '@next', 1), { line: 11, kind: 'cheap' });
    assert.deepEqual(def(src, SCOPES, '@loop', 1), { line: 23, kind: 'cheap' });
    assert.deepEqual(def(src, SCOPES, 'print', 3), { line: 10, kind: 'proc' });
    // putc is print's, not known outside it, and data is acia's.
    assert.equal(resolve(src, 26, { parts: ['putc'], absolute: false, col: 0, length: 4 }), undefined);
    assert.equal(resolve(src, 26, { parts: ['data'], absolute: false, col: 0, length: 4 }), undefined);
    assert.equal(resolve(src, 26, { parts: ['print', 'putc'], absolute: false, col: 0, length: 4 })?.line, 18);
});

test('a cheap local belongs to the labels around it', () => {
    const text = 'a:\n@x: nop\n  bra @x\nb = 1\n  bra @x\n@x: nop\n';
    const src = scan(text);
    assert.equal(def(src, text, '@x', 1)?.line, 1);
    assert.equal(def(src, text, '@x', 2)?.line, 5);
});

test('structures, unions and enums', () => {
    const text = [
        '        .enum   state', '        idle', '        hit     = 8', '        .endenum',
        '        .struct sprite', '        xpos    .word', '        .union', '        speed   .byte',
        '        .endunion', '        .endstruct',
        '        .enum', 'RED', 'GREEN', '        .endenum',
        '        lda #state::hit', '        sta sprite::speed,x', '        ldb #GREEN',
    ].join('\n');
    const src = scan(text);
    assert.deepEqual(def(src, text, 'state::hit', 0), { line: 2, kind: 'member' });
    assert.deepEqual(def(src, text, 'sprite::speed', 0), { line: 7, kind: 'member' });
    assert.deepEqual(def(src, text, 'GREEN', 1), { line: 12, kind: 'member' });
});

test('macros', () => {
    const text = [
        '        .macro  wait    count, step', '        .local  again', '        ldb     #count',
        'again:  decb', '        bne     again', '        .endmacro', '        wait    5',
    ].join('\n');
    const src = scan(text);
    assert.deepEqual(def(src, text, 'wait', 1), { line: 0, kind: 'macro' });
    assert.deepEqual(def(src, text, 'count', 1), { line: 0, kind: 'parameter' });
    assert.deepEqual(def(src, text, 'again', 2), { line: 3, kind: 'label' });
});

test('the counters of .repeat', () => {
    const text = [
        '        .repeat 2, i', '        .repeat 3, j', 'x:      .byte   i * 16 + j', '        .endrepeat',
        '        .endrepeat', '        .repeat 4, i', '        .byte   i', '        .endrep', '        .word x',
    ].join('\n');
    const src = scan(text);
    assert.deepEqual(def(src, text, 'i', 1), { line: 0, kind: 'parameter' });
    assert.deepEqual(def(src, text, 'j', 1), { line: 1, kind: 'parameter' });
    assert.deepEqual(def(src, text, 'i', 3), { line: 5, kind: 'parameter' });
    assert.deepEqual(def(src, text, 'x', 1), { line: 2, kind: 'label' });
    assert.deepEqual(outline(src).map((n) => n.name), ['x']);
    // A scope inside a .repeat.
    const text2 = '        .repeat 2, k\n        .scope\nhere:   .byte   here, k\n        .endscope\n        .endrepeat\n';
    const src2 = scan(text2);
    assert.deepEqual(def(src2, text2, 'here', 1), { line: 2, kind: 'label' });
    assert.deepEqual(def(src2, text2, 'k', 1), { line: 0, kind: 'parameter' });
});

test('global labels, other scopes, constants and imports', () => {
    const text = [
        '        .import putc, getc: direct', '        .global shared, mine', '        .scope s',
        '::top:  nop', '        .endscope', 's::n = 4', 'v       .set 1', 'mine:   rts',
        '        .export e = 2', '        jsr putc', '        jsr shared', '        jsr mine',
        '        lda #s::n+v+e', '        jsr top',
    ].join('\n');
    const src = scan(text);
    assert.deepEqual(def(src, text, 'putc', 1), { line: 0, kind: 'import' });
    assert.deepEqual(def(src, text, 'shared', 1), { line: 1, kind: 'import' });
    assert.deepEqual(def(src, text, 'mine', 2), { line: 7, kind: 'label' });
    assert.deepEqual(def(src, text, 's::n', 1), { line: 5, kind: 'constant' });
    assert.deepEqual(def(src, text, 'v', 1), { line: 6, kind: 'variable' });
    assert.deepEqual(def(src, text, 'e', 1), { line: 8, kind: 'constant' });
    assert.deepEqual(def(src, text, 'top', 1), { line: 3, kind: 'label' });
    assert.equal(exported(src, 'mine')?.line, 7);
    assert.equal(exported(src, 'e')?.line, 8);
    assert.equal(exported(src, 'shared'), undefined);
    assert.equal(exported(src, 'putc'), undefined);
});

test('includes and segments', () => {
    const src = scan('        .include "defs.inc"\n        .segment "VECTORS"\n        .bss\n.code\n');
    assert.deepEqual(src.includes, [{ name: 'defs.inc', line: 0, col: 17, length: 10 }]);
    assert.deepEqual(src.segments.map((s) => s.name), ['VECTORS', 'BSS', 'CODE']);
});

test('.org lines', () => {
    const src = scan('        .ORG $E000\nstart:  .org $F000 ; .org\n; .org $100\n        nop\n');
    assert.deepEqual(src.orgs, [0, 1]);
    assert.deepEqual(scan('        .segment "CODE"\n').orgs, []);
});

test('C comments are skipped', () => {
    const src = scan('a: /* b:\nc: */ d:\ne: nop /* f: */\n');
    assert.deepEqual(src.file.symbols.map((s) => s.name), ['a', 'd', 'e']);
});

test('the outline', () => {
    const tree = (nodes: OutlineNode[]): unknown => nodes.map((n) => n.children.length ? [n.name, tree(n.children)] : n.name);
    const src = scan(SCOPES + '        .segment "DATA"\n        .proc p\n        .rodata\nq: .byte 1\n        .endproc\n');
    assert.deepEqual(tree(outline(src)), [
        'newline', ['acia', ['status', 'data']], ['print', ['putc']], 'delay', 'size',
        '.segment "DATA"', ['p', ['.segment "RODATA"', 'q']],
    ]);
    const print = outline(src)[2];
    assert.deepEqual([print.line, print.endLine], [10, 20]);
});

test('what completion offers where', () => {
    assert.equal(completionContext('', 0), 'statement');
    assert.equal(completionContext('        ld', 10), 'statement');
    assert.equal(completionContext('loop:   ', 8), 'statement');
    assert.equal(completionContext('        .by', 11), 'statement');
    assert.equal(completionContext('        lda     #', 17), 'operand');
    assert.equal(completionContext('        lda     co', 18), 'operand');
    assert.equal(completionContext('        lda #1 ; co', 19), 'none');
    assert.equal(completionContext('        .byte "co', 17), 'none');
});

test('the names visible on a line', () => {
    const src = scan(SCOPES);
    const names = (line: number) => visible(src, line).map((s) => s.name).sort();
    assert.deepEqual(names(14), ['@done', '@next', 'acia', 'delay', 'newline', 'print', 'putc', 'size']);
    assert.deepEqual(names(24), ['@loop', 'acia', 'delay', 'newline', 'print', 'size']);
});
