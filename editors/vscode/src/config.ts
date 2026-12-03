// Reading an ld69 configuration for the editor help: its sections,
// their entries and the entries' attributes, and what goes where the
// cursor is. Nothing here uses VS Code's API.

export interface CfgToken {
    kind: 'word' | 'string' | 'number' | 'percent' | 'punct';
    text: string;
    line: number;
    col: number;
}

export interface Attribute {
    name: CfgToken;
    value: CfgToken[];
}

export interface Entry {
    name: CfgToken;
    attributes: Attribute[];
    endLine: number;
}

export interface Section {
    name: CfgToken;
    entries: Entry[];
    endLine: number;
}

export function tokenizeConfig(text: string): CfgToken[] {
    const tokens: CfgToken[] = [];
    const lines = text.split(/\r?\n/);
    lines.forEach((s, line) => {
        let i = 0;
        while (i < s.length) {
            const c = s[i];
            const start = i;
            let kind: CfgToken['kind'];
            if (c === '#') {
                break;
            } else if (/\s/.test(c)) {
                i++;
                continue;
            } else if (/[A-Za-z_]/.test(c)) {
                while (i < s.length && /[A-Za-z0-9_]/.test(s[i])) {
                    i++;
                }
                kind = 'word';
            } else if (/[0-9]/.test(c) || (c === '$' && /[0-9A-Fa-f]/.test(s[i + 1] ?? ''))
                || (c === '%' && /[01]/.test(s[i + 1] ?? ''))) {
                i++;
                while (i < s.length && /[0-9A-Fa-f]/.test(s[i])) {
                    i++;
                }
                kind = 'number';
            } else if (c === '%' && /[OoSs]/.test(s[i + 1] ?? '')) {
                i += 2;
                kind = 'percent';
            } else if (c === '"') {
                const end = s.indexOf('"', i + 1);
                i = end < 0 ? s.length : end + 1;
                kind = 'string';
            } else {
                i++;
                kind = 'punct';
            }
            tokens.push({ kind, text: s.slice(start, i), line, col: start });
        }
    });
    return tokens;
}

// The sections, with what they hold so far: a configuration being
// edited can be incomplete, and is read as far as it goes.
export function parseConfig(text: string): Section[] {
    const tokens = tokenizeConfig(text);
    const sections: Section[] = [];
    let i = 0;
    const lastLine = text.split(/\r?\n/).length - 1;
    while (i < tokens.length) {
        const name = tokens[i];
        if (name.kind !== 'word' || tokens[i + 1]?.text !== '{') {
            i++;
            continue;
        }
        const section: Section = { name, entries: [], endLine: lastLine };
        sections.push(section);
        i += 2;
        let entry: Entry | undefined;
        let attribute: Attribute | undefined;
        for (; i < tokens.length; i++) {
            const t = tokens[i];
            const next = tokens[i + 1];
            if (t.text === '}') {
                section.endLine = t.line;
                if (entry) {
                    entry.endLine = t.line;
                }
                i++;
                break;
            }
            if (!entry) {
                if (next?.text === ':' && t.kind !== 'punct') {
                    entry = { name: t, attributes: [], endLine: lastLine };
                    section.entries.push(entry);
                    i++;
                }
            } else if (t.text === ';') {
                entry.endLine = t.line;
                entry = undefined;
                attribute = undefined;
            } else if (t.kind === 'word' && next?.text === '=') {
                attribute = { name: t, value: [] };
                entry.attributes.push(attribute);
                i++;
            } else if (t.text === ',') {
                attribute = undefined;
            } else if (attribute) {
                attribute.value.push(t);
            }
        }
    }
    return sections;
}

// What goes at a place in a configuration, for completion: a section's
// name, an attribute of an entry in a section, or a value of an
// attribute.
export type ConfigContext =
    | { kind: 'section' }
    | { kind: 'entry'; section: string }
    | { kind: 'attribute'; section: string }
    | { kind: 'value'; section: string; attribute: string }
    | { kind: 'none' };

export function configContext(text: string, line: number, col: number): ConfigContext {
    const lines = text.split(/\r?\n/);
    const here = lines[line] ?? '';
    // In a comment or a string, nothing: a word typed there wouldn't
    // be a token of its own.
    const before = here.slice(0, col);
    const probe = tokenizeConfig(before + 'x');
    const end = probe[probe.length - 1];
    if (!end || end.col + end.text.length !== col + 1 || end.kind === 'string') {
        return { kind: 'none' };
    }
    // The tokens before the place, but for the word being typed.
    const prefix = lines.slice(0, line).concat(before).join('\n');
    const tokens = tokenizeConfig(prefix);
    const last = tokens[tokens.length - 1];
    if (last && last.line === line && last.col + last.text.length === col && last.kind !== 'punct') {
        tokens.pop();
    }
    let section: string | undefined;
    let state: 'entry' | 'attribute' | 'value' = 'entry';
    let attribute = '';
    for (let i = 0; i < tokens.length; i++) {
        const t = tokens[i];
        if (section === undefined) {
            if (t.text === '{' && tokens[i - 1]?.kind === 'word') {
                section = tokens[i - 1].text.toUpperCase();
                state = 'entry';
            }
            continue;
        }
        if (t.text === '}') {
            section = undefined;
        } else if (t.text === ';') {
            state = 'entry';
        } else if (state === 'entry' && t.text === ':') {
            state = 'attribute';
        } else if (state !== 'entry' && t.text === ',') {
            state = 'attribute';
        } else if (state !== 'entry' && t.text === '=' && tokens[i - 1]?.kind === 'word') {
            state = 'value';
            attribute = tokens[i - 1].text.toLowerCase();
        } else if (state === 'value' && tokens[i - 1]?.text !== '=' && t.kind === 'word' && tokens[i + 1]?.text === '=') {
            // Commas between attributes may be left out.
            state = 'attribute';
        } else if (state === 'value' && tokens[i - 1]?.text === '=' && t.kind !== 'punct') {
            // A value written: what follows is another attribute,
            // unless an operator follows.
            if (!/^[-+*/(]$/.test(tokens[i + 1]?.text ?? '')) {
                state = 'attribute';
            }
        }
    }
    if (section === undefined) {
        return { kind: 'section' };
    }
    if (state === 'value') {
        return { kind: 'value', section, attribute };
    }
    return state === 'entry' ? { kind: 'entry', section } : { kind: 'attribute', section };
}

// The token at a place, and the section, entry and attribute it is in.
export function configAt(sections: Section[], line: number, col: number):
    { token: CfgToken; section: Section; entry?: Entry; attribute?: Attribute } | undefined {
    const at = (t: CfgToken) => t.line === line && t.col <= col && col <= t.col + t.text.length;
    for (const section of sections) {
        if (at(section.name)) {
            return { token: section.name, section };
        }
        for (const entry of section.entries) {
            if (at(entry.name)) {
                return { token: entry.name, section, entry };
            }
            for (const attribute of entry.attributes) {
                if (at(attribute.name)) {
                    return { token: attribute.name, section, entry, attribute };
                }
                const token = attribute.value.find(at);
                if (token) {
                    return { token, section, entry, attribute };
                }
            }
        }
    }
    return undefined;
}

// The entries of the sections of a name (MEMORY, say), in any case.
export function entriesOf(sections: Section[], name: string): Entry[] {
    return sections.filter((s) => s.name.text.toUpperCase() === name).flatMap((s) => s.entries);
}

// Where a name used in a value is defined: a memory area for a
// segment's `load` or `run`, otherwise a symbol of SYMBOLS.
export function configDefinition(sections: Section[], line: number, col: number): Entry | undefined {
    const found = configAt(sections, line, col);
    if (!found?.attribute || found.token.kind !== 'word' || !found.attribute.value.includes(found.token)) {
        return undefined;
    }
    const attr = found.attribute.name.text.toLowerCase();
    const where = found.section.name.text.toUpperCase() === 'SEGMENTS' && (attr === 'load' || attr === 'run')
        ? 'MEMORY' : 'SYMBOLS';
    return entriesOf(sections, where).find((e) => e.name.text === found.token.text);
}
