// Syntax highlighting for the manual's code blocks: ```ca69 for ca69
// sources and ```ld69-config for ld69's configuration files.
//
// mdBook's highlight.js (10.1.1) knows neither. mdBook highlights the
// blocks before it loads this file, leaving blocks in a language it
// doesn't know as plain text, so this registers the two languages and
// highlights those blocks again.

(function () {
    'use strict';

    if (typeof hljs === 'undefined') {
        return;
    }

    // The 6809's and 6309's mnemonics (src/common/opcodes.c).
    const MNEMONICS =
        'abx adca adcb adcd adcr adda addb addd adde addf addr addw aim ' +
        'anda andb andcc andd andr asl asla aslb asld asr asra asrb asrd ' +
        'band bcc bcs beor beq bge bgt bhi bhs biand bieor bior bita bitb ' +
        'bitd bitmd ble blo bls blt bmi bne bor bpl bra brn bsr bvc bvs ' +
        'clr clra clrb clrd clre clrf clrw cmpa cmpb cmpd cmpe cmpf cmpr ' +
        'cmps cmpu cmpw cmpx cmpy com coma comb comd come comf comw cwai ' +
        'daa dec deca decb decd dece decf decw divd divq eim eora eorb ' +
        'eord eorr exg inc inca incb incd ince incf incw jmp jsr lbcc lbcs ' +
        'lbeq lbge lbgt lbhi lbhs lble lblo lbls lblt lbmi lbne lbpl lbra ' +
        'lbrn lbsr lbvc lbvs lda ldb ldbt ldd lde ldf ldmd ldq lds ldu ldw ' +
        'ldx ldy leas leau leax leay lsl lsla lslb lsld lsr lsra lsrb lsrd ' +
        'lsrw mul muld neg nega negb negd nop oim ora orb orcc ord orr pshs ' +
        'pshsw pshu pshuw puls pulsw pulu puluw rol rola rolb rold rolw ror ' +
        'rora rorb rord rorw rti rts sbca sbcb sbcd sbcr sex sexw sta stb ' +
        'stbt std ste stf stq sts stu stw stx sty suba subb subd sube subf ' +
        'subr subw swi swi2 swi3 sync tfm tfr tim tst tsta tstb tstd tste ' +
        'tstf tstw';

    // Register names, in operands (src/ca69/insn.c).
    const REGISTERS = 'a b d e f w q v x y u s pc pcr cc dp';

    const NUMBER = {
        className: 'number',
        variants: [
            { begin: /\$[0-9a-f]+/ },
            { begin: /%[01]+/ },
            { begin: /\b[0-9][0-9a-f]*h\b/ },
            { begin: /\b0x[0-9a-f]+\b/ },
            { begin: /\b[0-9]+\b/ },
        ],
        relevance: 0,
    };

    hljs.registerLanguage('ca69', function (hljs) {
        return {
            name: 'ca69',
            case_insensitive: true,
            keywords: {
                keyword: MNEMONICS,
                built_in: REGISTERS,
            },
            contains: [
                hljs.COMMENT(';', '$'),
                // A label: a name, `::name` or `:` at the start of a line,
                // then a colon.
                {
                    className: 'title',
                    begin: /^[ \t]*(?:(?:::)?[@a-z_][a-z0-9_@]*(?:::[a-z_][a-z0-9_]*)*)?:(?!:)/,
                    relevance: 0,
                },
                // Directives, and the functions and operators that are
                // written like them (.lobyte, .sizeof, .and).
                {
                    className: 'meta',
                    begin: /\.[a-z_][a-z0-9_]*/,
                    relevance: 0,
                },
                {
                    className: 'string',
                    begin: '"',
                    end: '"',
                    illegal: '\\n',
                    contains: [hljs.BACKSLASH_ESCAPE],
                },
                {
                    className: 'string',
                    begin: /'(?:\\.|[^\\'\n])'/,
                },
                NUMBER,
            ],
        };
    });

    hljs.registerLanguage('ld69-config', function (hljs) {
        return {
            name: 'ld69 configuration',
            case_insensitive: true,
            keywords: {
                keyword: 'memory segments symbols features files formats ' +
                    'startaddress condes',
                attr: 'addrsize align align_load bank default define file ' +
                    'fill fillval format load name offset optional run ' +
                    'segment size start type value',
                literal: 'ro rw bss zp yes no true false bin binary srec ' +
                    'ihex import export weak abs absolute direct',
            },
            contains: [
                hljs.HASH_COMMENT_MODE,
                hljs.QUOTE_STRING_MODE,
                // %O (the output file) and %S (the start address).
                {
                    className: 'variable',
                    begin: /%[os]\b/,
                },
                // A memory area, segment, symbol or file being described.
                {
                    className: 'title',
                    begin: /^[ \t]*(?:[a-z_][a-z0-9_]*|%o|"[^"\n]*")(?=[ \t]*:)/,
                    relevance: 0,
                },
                NUMBER,
            ],
        };
    });

    document
        .querySelectorAll('code.language-ca69, code.language-ld69-config')
        .forEach(function (block) {
            hljs.highlightBlock(block);
        });
})();
