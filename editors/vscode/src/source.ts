// Reading a ca69 source for the editor help: its symbols, the scopes
// they are in, the files it includes and its segment changes. This is
// done from the text alone, a line at a time, without assembling, so
// it knows only what each line says: a name defined by a macro's
// expansion or a .define isn't seen. Nothing here uses VS Code's API,
// so the unit tests run without it.

export interface Token {
    kind: 'name' | 'keyword' | 'string' | 'char' | 'number' | 'punct';
    text: string;
    col: number;
}

export type SymbolKind =
    | 'label' | 'constant' | 'variable' | 'member' | 'cheap'
    | 'proc' | 'scope' | 'struct' | 'union' | 'enum'
    | 'macro' | 'parameter' | 'local' | 'define' | 'import';

export interface Symbol {
    name: string;
    kind: SymbolKind;
    line: number;
    col: number;
    // The line its definition ends on: a scope's end, for a scope.
    endLine: number;
    scope: Scope;
    // The scope that a proc, scope, structure, union, enum or macro opens.
    inner?: Scope;
    // For a cheap local, the set of cheap locals it is in.
    region?: number;
}

export type ScopeKind = 'file' | 'proc' | 'scope' | 'struct' | 'union' | 'enum' | 'macro' | 'repeat';

export interface Scope {
    name: string;
    kind: ScopeKind;
    parent?: Scope;
    scopes: Scope[];
    symbols: Symbol[];
    startLine: number;
    endLine: number;
}

export interface Place {
    name: string;
    line: number;
    col: number;
    length: number;
}

export interface Source {
    lines: string[];
    file: Scope;
    includes: Place[];
    segments: Place[];
    // The lines with a .org: the blocks of `ca69 -A`.
    orgs: number[];
    // Names exported (.export, .exportdp) and declared global
    // (.global, .globaldp), in the scope they were named in.
    exports: Symbol[];
    // Each line's set of cheap locals, after its label.
    regions: number[];
}

const NAME_START = /[A-Za-z_]/;
const NAME_CHAR = /[A-Za-z0-9_]/;

// The tokens of a line, to its comment.
export function tokenize(line: string): Token[] {
    const tokens: Token[] = [];
    let i = 0;
    while (i < line.length) {
        const c = line[i];
        const start = i;
        if (c === ';') {
            break;
        } else if (c === ' ' || c === '\t' || c === '\r') {
            i++;
            continue;
        } else if (NAME_START.test(c) || (c === '@' && NAME_START.test(line[i + 1] ?? ''))) {
            i++;
            while (i < line.length && NAME_CHAR.test(line[i])) {
                i++;
            }
            tokens.push({ kind: 'name', text: line.slice(start, i), col: start });
        } else if (c === '.' && NAME_START.test(line[i + 1] ?? '')) {
            i++;
            while (i < line.length && NAME_CHAR.test(line[i])) {
                i++;
            }
            tokens.push({ kind: 'keyword', text: line.slice(start, i).toLowerCase(), col: start });
        } else if (/[0-9]/.test(c) || ((c === '$' || c === '%') && /[0-9A-Fa-f]/.test(line[i + 1] ?? ''))) {
            i++;
            while (i < line.length && /[0-9A-Za-z_]/.test(line[i])) {
                i++;
            }
            tokens.push({ kind: 'number', text: line.slice(start, i), col: start });
        } else if (c === '"') {
            const end = line.indexOf('"', i + 1);
            i = end < 0 ? line.length : end + 1;
            tokens.push({ kind: 'string', text: line.slice(start, i), col: start });
        } else if (c === "'") {
            i = Math.min(line.length, line[i + 2] === "'" ? i + 3 : i + 2);
            tokens.push({ kind: 'char', text: line.slice(start, i), col: start });
        } else if (c === ':' && (line[i + 1] === ':' || line[i + 1] === '=')) {
            i += 2;
            tokens.push({ kind: 'punct', text: line.slice(start, i), col: start });
        } else {
            i++;
            tokens.push({ kind: 'punct', text: c, col: start });
        }
    }
    return tokens;
}

// Where a line's statement starts: after its label, if it has one.
export function statementStart(tokens: Token[]): number {
    const [t0, t1, t2] = tokens;
    if (t0?.kind === 'punct' && t0.text === ':') {
        return 1;
    }
    if (t0?.kind === 'punct' && t0.text === '::' && t1?.kind === 'name' && t2?.text === ':') {
        return 3;
    }
    if (t0?.kind === 'name' && t1?.kind === 'punct' && t1.text === ':') {
        return 2;
    }
    return 0;
}

// The string a directive names, without its quotes.
function unquote(t: Token | undefined): string | undefined {
    return t?.kind === 'string' ? t.text.slice(1, t.text.endsWith('"') && t.text.length > 1 ? -1 : undefined) : undefined;
}

const BLOCKS: Record<string, ScopeKind> = {
    '.proc': 'proc', '.scope': 'scope', '.struct': 'struct', '.union': 'union', '.enum': 'enum',
    '.macro': 'macro', '.mac': 'macro',
};
const ENDS: Record<string, ScopeKind> = {
    '.endproc': 'proc', '.endscope': 'scope', '.endstruct': 'struct', '.endunion': 'union',
    '.endenum': 'enum', '.endmacro': 'macro', '.endmac': 'macro', '.endrepeat': 'repeat', '.endrep': 'repeat',
};
const SEGMENT_SHORTCUTS: Record<string, string> = {
    '.code': 'CODE', '.data': 'DATA', '.bss': 'BSS', '.rodata': 'RODATA',
};
const IMPORTS = new Set(['.import', '.importdp', '.forceimport']);
const EXPORTS = new Set(['.export', '.exportdp', '.global', '.globaldp']);

// An open block. Symbols go in its scope, which for a structure,
// union or enum without a name, or a .repeat, is the scope around it.
// A .repeat's counter is in a scope of its own, `counter`.
interface Frame {
    kind: ScopeKind;
    scope: Scope;
    symbol?: Symbol;
    counter?: Scope;
}

// The names in a list (`.import a, b: direct`, `.export c = 1`), each
// with whether `=` follows it, and whether a comma comes before it.
function nameList(tokens: Token[], from: number): { token: Token; defined: boolean; afterComma: boolean }[] {
    const out: { token: Token; defined: boolean; afterComma: boolean }[] = [];
    let expectName = true;
    let afterComma = false;
    let depth = 0;
    for (let i = from; i < tokens.length; i++) {
        const t = tokens[i];
        if (t.text === '(') {
            depth++;
        } else if (t.text === ')') {
            depth--;
        } else if (t.text === ',' && depth === 0) {
            expectName = true;
            afterComma = true;
        } else if (expectName && t.kind === 'name') {
            const next = tokens[i + 1]?.text;
            out.push({ token: t, defined: next === '=' || next === ':=', afterComma });
            expectName = false;
        } else {
            expectName = false;
        }
    }
    return out;
}

export function scan(text: string): Source {
    const lines = text.split(/\r?\n/);
    const file: Scope = { name: '', kind: 'file', scopes: [], symbols: [], startLine: 0, endLine: lines.length - 1 };
    const src: Source = { lines, file, includes: [], segments: [], orgs: [], exports: [], regions: [] };
    const frames: Frame[] = [{ kind: 'file', scope: file }];
    let region = 0;
    let inComment = false;

    const top = () => frames[frames.length - 1];
    const define = (t: Token, kind: SymbolKind, line: number, scope = top().scope): Symbol => {
        const sym: Symbol = { name: t.text, kind, line, col: t.col, endLine: line, scope };
        if (kind === 'cheap') {
            sym.region = region;
        }
        scope.symbols.push(sym);
        return sym;
    };
    // The scope a new scope is in: the current one, or inside a
    // .repeat, the one of its counter.
    const around = () => top().counter ?? top().scope;
    const open = (kind: ScopeKind, name: Token | undefined, line: number) => {
        const outer = top().scope;
        if (!name && kind !== 'scope' && kind !== 'macro' && kind !== 'proc') {
            // An anonymous structure, union or enum: its members are
            // the scope around's.
            frames.push({ kind, scope: outer });
            return;
        }
        const scope: Scope = {
            name: name?.text ?? '', kind, parent: around(), scopes: [], symbols: [], startLine: line,
            endLine: lines.length - 1,
        };
        around().scopes.push(scope);
        let symbol: Symbol | undefined;
        if (name) {
            symbol = define(name, kind as SymbolKind, line, outer);
            symbol.inner = scope;
            symbol.endLine = scope.endLine;
        }
        frames.push({ kind, scope, symbol });
    };

    for (let line = 0; line < lines.length; line++) {
        let text = lines[line];
        // A /* */ comment (.feature c_comments) is blanked out.
        if (inComment) {
            const end = text.indexOf('*/');
            if (end < 0) {
                src.regions.push(region);
                continue;
            }
            text = ' '.repeat(end + 2) + text.slice(end + 2);
            inComment = false;
        }
        const tokens = tokenize(text);
        for (let i = 0; i + 1 < tokens.length; i++) {
            if (tokens[i].text === '/' && tokens[i + 1].text === '*' && tokens[i + 1].col === tokens[i].col + 1) {
                const end = text.indexOf('*/', tokens[i + 1].col + 1);
                if (end < 0) {
                    inComment = true;
                    tokens.length = i;
                } else {
                    tokens.splice(i, tokens.length, ...tokenize(' '.repeat(end + 2) + text.slice(end + 2)));
                }
                break;
            }
        }

        let i = statementStart(tokens);
        if (i === 2) {
            const label = tokens[0];
            if (label.text.startsWith('@')) {
                define(label, 'cheap', line);
            } else {
                region++;
                define(label, 'label', line);
            }
        } else if (i === 3) {
            region++;
            define(tokens[1], 'label', line, file);
        }

        const t = tokens[i];
        const t1 = tokens[i + 1];
        const frame = top();
        if (t?.kind === 'name' && (t1?.text === '=' || t1?.text === ':=')) {
            if (frame.kind === 'enum') {
                define(t, 'member', line);
            } else if (!t.text.startsWith('@')) {
                region++;
                define(t, 'constant', line);
            }
        } else if (t?.kind === 'name' && t1?.text === '.set') {
            region++;
            define(t, 'variable', line);
        } else if (t?.kind === 'name' && t1?.text === '::') {
            // `scope::name = value`: a constant in another scope.
            let scope: Scope | undefined;
            let j = i;
            const parts: string[] = [];
            while (tokens[j]?.kind === 'name' && tokens[j + 1]?.text === '::') {
                parts.push(tokens[j].text);
                j += 2;
            }
            if (tokens[j]?.kind === 'name' && tokens[j + 1]?.text === '=') {
                scope = findScope(frame.scope, parts, false);
                if (scope) {
                    region++;
                    define(tokens[j], 'constant', line, scope);
                }
            }
        } else if (t?.kind === 'name' && (frame.kind === 'struct' || frame.kind === 'union')) {
            define(t, 'member', line);
        } else if (t?.kind === 'name' && frame.kind === 'enum') {
            define(t, 'member', line);
        } else if (t?.kind === 'keyword') {
            const word = t.text;
            if (word in BLOCKS) {
                const kind = BLOCKS[word];
                const name = t1?.kind === 'name' ? t1 : undefined;
                if (kind === 'proc') {
                    region++;
                }
                // A macro's name is global, but shown where it is defined.
                open(kind, name, line);
                if (kind === 'macro' && name) {
                    nameList(tokens, i + 2).forEach((p) => define(p.token, 'parameter', line));
                }
            } else if (word === '.repeat') {
                // `.repeat count, i`: the counter is known to the lines repeated.
                const frame: Frame = { kind: 'repeat', scope: top().scope };
                const counter = nameList(tokens, i + 1).find((n) => n.afterComma)?.token;
                if (counter) {
                    frame.counter = {
                        name: '', kind: 'repeat', parent: around(), scopes: [], symbols: [], startLine: line,
                        endLine: lines.length - 1,
                    };
                    around().scopes.push(frame.counter);
                    define(counter, 'parameter', line, frame.counter);
                }
                frames.push(frame);
            } else if (word in ENDS) {
                if (frames.length > 1 && top().kind === ENDS[word]) {
                    const closed = frames.pop()!;
                    if (closed.counter) {
                        closed.counter.endLine = line;
                    }
                    if (closed.scope !== top().scope) {
                        closed.scope.endLine = line;
                        region++;
                    }
                    if (closed.symbol) {
                        closed.symbol.endLine = line;
                    }
                }
            } else if (word === '.segment') {
                const name = unquote(t1);
                if (name !== undefined) {
                    src.segments.push({ name, line, col: t.col, length: t1.col + t1.text.length - t.col });
                }
            } else if (word in SEGMENT_SHORTCUTS) {
                src.segments.push({ name: SEGMENT_SHORTCUTS[word], line, col: t.col, length: word.length });
            } else if (word === '.org') {
                src.orgs.push(line);
            } else if (word === '.include') {
                const name = unquote(t1);
                if (name !== undefined) {
                    src.includes.push({ name, line, col: t1.col, length: t1.text.length });
                }
            } else if (IMPORTS.has(word)) {
                nameList(tokens, i + 1).forEach((n) => define(n.token, 'import', line));
            } else if (EXPORTS.has(word)) {
                for (const n of nameList(tokens, i + 1)) {
                    if (n.defined) {
                        region++;
                        define(n.token, 'constant', line);
                    }
                    const declared: Symbol = {
                        name: n.token.text, kind: 'import', line, col: n.token.col, endLine: line, scope: frame.scope,
                    };
                    src.exports.push(declared);
                    // A global that the source doesn't define is imported.
                    if (word.startsWith('.global') && !n.defined) {
                        frame.scope.symbols.push(declared);
                    }
                }
            } else if (word === '.local' && frame.kind === 'macro') {
                nameList(tokens, i + 1).forEach((n) => define(n.token, 'local', line));
            } else if (word === '.define' && t1?.kind === 'name') {
                define(t1, 'define', line, file);
            }
        }
        src.regions.push(region);
    }
    return src;
}

// The innermost scope a line is in.
export function scopeAt(src: Source, line: number): Scope {
    let scope = src.file;
    for (;;) {
        const inner = scope.scopes.find((s) => s.startLine < line && line <= s.endLine);
        if (!inner) {
            return scope;
        }
        scope = inner;
    }
}

// What a name in a scope is: its definition if it has one, otherwise
// its declaration (as an import, or with .local).
function own(scope: Scope, name: string, wantScope: boolean): Symbol | undefined {
    let found: Symbol | undefined;
    for (const s of scope.symbols) {
        if (s.name !== name || s.kind === 'cheap' || (wantScope && !s.inner)) {
            continue;
        }
        if (s.kind !== 'import' && s.kind !== 'local') {
            return s;
        }
        found ??= s;
    }
    return found;
}

// The scope that `a::b` names, looked for from `from` outwards.
function findScope(from: Scope, parts: string[], absolute: boolean): Scope | undefined {
    let scope: Scope | undefined;
    for (let s: Scope | undefined = absolute ? root(from) : from; s && !scope; s = s.parent) {
        scope = own(s, parts[0], true)?.inner;
    }
    for (const part of parts.slice(1)) {
        scope = scope && own(scope, part, true)?.inner;
    }
    return scope;
}

function root(scope: Scope): Scope {
    while (scope.parent) {
        scope = scope.parent;
    }
    return scope;
}

// A name as written: `a::b::c`, `::name`, `@local` or `name`.
export interface Name {
    parts: string[];
    absolute: boolean;
    // Where the part asked about is on its line.
    col: number;
    length: number;
}

// The name at a column of a line, up to the part the column is in
// (`a::b` for `b` in `a::b::c`), or undefined if it isn't in one.
export function nameAt(line: string, col: number): Name | undefined {
    const tokens = tokenize(line);
    const at = tokens.findIndex((t) => t.kind === 'name' && t.col <= col && col <= t.col + t.text.length);
    if (at < 0) {
        return undefined;
    }
    const adjacent = (a: Token, b: Token) => a.col + a.text.length === b.col;
    let first = at;
    while (first >= 2 && tokens[first - 1].text === '::' && tokens[first - 2].kind === 'name'
        && adjacent(tokens[first - 1], tokens[first]) && adjacent(tokens[first - 2], tokens[first - 1])) {
        first -= 2;
    }
    const absolute = first >= 1 && tokens[first - 1].text === '::' && adjacent(tokens[first - 1], tokens[first])
        && !(first >= 2 && adjacent(tokens[first - 2], tokens[first - 1]));
    const parts: string[] = [];
    for (let i = first; i <= at; i += 2) {
        parts.push(tokens[i].text);
    }
    return { parts, absolute, col: tokens[at].col, length: tokens[at].text.length };
}

// The symbol a name used on a line refers to, in this source alone.
export function resolve(src: Source, line: number, name: Name): Symbol | undefined {
    const [first] = name.parts;
    if (name.parts.length === 1 && first.startsWith('@')) {
        const region = src.regions[line];
        const all: Symbol[] = [];
        collect(src.file, all);
        return all.find((s) => s.kind === 'cheap' && s.name === first && s.region === region);
    }
    const from = scopeAt(src, line);
    const last = name.parts[name.parts.length - 1];
    if (name.parts.length > 1) {
        const scope = findScope(from, name.parts.slice(0, -1), name.absolute);
        return scope && own(scope, last, false);
    }
    for (let s: Scope | undefined = name.absolute ? src.file : from; s; s = s.parent) {
        const found = own(s, last, false);
        if (found) {
            return found;
        }
    }
    // Macros and .defines are global, wherever they are defined.
    const all: Symbol[] = [];
    collect(src.file, all);
    return all.find((s) => s.name === last && (s.kind === 'macro' || s.kind === 'define'));
}

// Every symbol of a scope and the scopes in it.
export function collect(scope: Scope, out: Symbol[]): Symbol[] {
    out.push(...scope.symbols);
    scope.scopes.forEach((s) => collect(s, out));
    return out;
}

// The symbols that a name on a line could refer to without `::`: those
// of its scope and the scopes around it, and the cheap locals of its
// set. For completion.
export function visible(src: Source, line: number): Symbol[] {
    const out: Symbol[] = [];
    const seen = new Set<string>();
    for (let s: Scope | undefined = scopeAt(src, line); s; s = s.parent) {
        for (const sym of s.symbols) {
            const cheapHere = sym.kind === 'cheap' && sym.region === src.regions[line];
            if ((sym.kind !== 'cheap' || cheapHere) && !seen.has(sym.name)) {
                seen.add(sym.name);
                out.push(sym);
            }
        }
    }
    for (const sym of collect(src.file, [])) {
        if ((sym.kind === 'macro' || sym.kind === 'define') && !seen.has(sym.name)) {
            seen.add(sym.name);
            out.push(sym);
        }
    }
    return out;
}

// The exported names a source defines, for finding an import's
// definition in another source.
export function exported(src: Source, name: string): Symbol | undefined {
    for (const e of src.exports) {
        if (e.name !== name) {
            continue;
        }
        for (let s: Scope | undefined = e.scope; s; s = s.parent) {
            const found = own(s, name, false);
            if (found && found.kind !== 'import') {
                return found;
            }
        }
    }
    return undefined;
}

// What a line is, for completion: in a comment or string, where the
// statement's first word goes, or in its operand.
export function completionContext(line: string, col: number): 'none' | 'statement' | 'operand' {
    // A word typed at the column would be the last token, unless the
    // column is in a comment or a string.
    const probe = tokenize(line.slice(0, col) + 'x');
    const last = probe[probe.length - 1];
    if (!last || last.col + last.text.length !== col + 1 || last.kind === 'string' || last.kind === 'char') {
        return 'none';
    }
    return probe.length - 1 === statementStart(probe) ? 'statement' : 'operand';
}

// The outline of a source: labels and constants, nested under the
// scopes they are in, and the segment changes.
export interface OutlineNode {
    name: string;
    kind: SymbolKind | 'segment';
    line: number;
    col: number;
    length: number;
    endLine: number;
    children: OutlineNode[];
}

const IN_OUTLINE = new Set<SymbolKind>([
    'label', 'constant', 'variable', 'member', 'proc', 'scope', 'struct', 'union', 'enum', 'macro',
]);

export function outline(src: Source): OutlineNode[] {
    const nodes = new Map<Scope, OutlineNode[]>();
    const build = (scope: Scope, out: OutlineNode[] = []): OutlineNode[] => {
        nodes.set(scope, out);
        for (const sym of scope.symbols) {
            if (!IN_OUTLINE.has(sym.kind)) {
                continue;
            }
            out.push({
                name: sym.name, kind: sym.kind, line: sym.line, col: sym.col, length: sym.name.length,
                endLine: sym.endLine, children: sym.inner ? build(sym.inner) : [],
            });
        }
        // The contents of a scope without a name are shown in the scope around.
        scope.scopes.filter((s) => !s.name).forEach((s) => build(s, out));
        return out;
    };
    const top = build(src.file);
    for (const seg of src.segments) {
        const list = nodes.get(scopeAt(src, seg.line)) ?? top;
        list.push({
            name: `.segment "${seg.name}"`, kind: 'segment', line: seg.line, col: seg.col, length: seg.length,
            endLine: seg.line, children: [],
        });
    }
    const sort = (list: OutlineNode[]) => {
        list.sort((a, b) => a.line - b.line || a.col - b.col);
        list.forEach((n) => sort(n.children));
    };
    sort(top);
    return top;
}
