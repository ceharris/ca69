// The ca69 extension's entry point. Languages, grammars and problem
// matchers are contributed by package.json. This code switches `.cfg`
// files that are ld69 configurations to the ld69-config language, and
// gives the editor help (hover, completion, outline and go to
// definition) for sources and configurations, from source.ts,
// workspace.ts, config.ts and help.ts, which don't use VS Code's API.

import * as fs from 'node:fs';
import * as path from 'node:path';
import * as vscode from 'vscode';
import { isLinkerConfig } from './detect';
import {
    configAt, configContext, configDefinition, entriesOf, parseConfig, Section,
} from './config';
import {
    attributeHover, Data, keyword, keywordHover, KIND_NAMES, mnemonic, mnemonicHover, sectionHover, symbolHover,
} from './help';
import {
    collect, completionContext, exported, nameAt, outline, OutlineNode, scan, Source, statementStart, SymbolKind,
    tokenize, visible,
} from './source';
import { definition, Found, included, Loader } from './workspace';

// The languages VS Code gives a `.cfg` file when nothing else claims
// it (its built-in `properties` language claims `.cfg`).
const DETECTED_FROM = new Set(['properties', 'plaintext']);

function detect(doc: vscode.TextDocument): void {
    if (!doc.fileName.toLowerCase().endsWith('.cfg') || !DETECTED_FROM.has(doc.languageId)) {
        return;
    }
    if (!vscode.workspace.getConfiguration('ca69', doc).get<boolean>('detectLinkerConfigs', true)) {
        return;
    }
    if (isLinkerConfig(doc.getText())) {
        void vscode.languages.setTextDocumentLanguage(doc, 'ld69-config');
    }
}

// Sources, scanned once for each version: an open editor's text, or
// else the file's.
class Sources implements Loader {
    private cache = new Map<string, { key: string; src: Source }>();

    load(file: string): Source | undefined {
        const doc = vscode.workspace.textDocuments.find((d) => d.uri.scheme === 'file' && d.uri.fsPath === file);
        let key: string;
        let text: () => string;
        if (doc) {
            key = `v${doc.version}`;
            text = () => doc.getText();
        } else {
            try {
                const stat = fs.statSync(file);
                if (!stat.isFile()) {
                    return undefined;
                }
                key = `t${stat.mtimeMs}`;
            } catch {
                return undefined;
            }
            text = () => fs.readFileSync(file, 'utf8');
        }
        const cached = this.cache.get(file);
        if (cached?.key === key) {
            return cached.src;
        }
        const src = scan(text());
        this.cache.set(file, { key, src });
        return src;
    }

    forDocument(doc: vscode.TextDocument): Source {
        return doc.uri.scheme === 'file' ? this.load(doc.uri.fsPath)! : scan(doc.getText());
    }
}

const SOURCES = '**/*.{s,s69,inc}';

// The include directories of the setting ca69.includeDirs, relative
// to the document's workspace folder.
function includeDirs(doc: vscode.TextDocument): string[] {
    const dirs = vscode.workspace.getConfiguration('ca69', doc).get<string[]>('includeDirs', []);
    const folder = vscode.workspace.getWorkspaceFolder(doc.uri)?.uri.fsPath ?? path.dirname(doc.uri.fsPath);
    return dirs.map((d) => path.resolve(folder, d));
}

const SYMBOL_KINDS: Record<SymbolKind | 'segment', vscode.SymbolKind> = {
    label: vscode.SymbolKind.Field, constant: vscode.SymbolKind.Constant, variable: vscode.SymbolKind.Variable,
    member: vscode.SymbolKind.Field, cheap: vscode.SymbolKind.Field, proc: vscode.SymbolKind.Function,
    scope: vscode.SymbolKind.Namespace, struct: vscode.SymbolKind.Struct, union: vscode.SymbolKind.Struct,
    enum: vscode.SymbolKind.Enum, macro: vscode.SymbolKind.Module, parameter: vscode.SymbolKind.Variable,
    local: vscode.SymbolKind.Variable, define: vscode.SymbolKind.Constant, import: vscode.SymbolKind.Field,
    segment: vscode.SymbolKind.Package,
};

const COMPLETION_KINDS: Record<SymbolKind, vscode.CompletionItemKind> = {
    label: vscode.CompletionItemKind.Field, constant: vscode.CompletionItemKind.Constant,
    variable: vscode.CompletionItemKind.Variable, member: vscode.CompletionItemKind.Field,
    cheap: vscode.CompletionItemKind.Field, proc: vscode.CompletionItemKind.Function,
    scope: vscode.CompletionItemKind.Module, struct: vscode.CompletionItemKind.Struct,
    union: vscode.CompletionItemKind.Struct, enum: vscode.CompletionItemKind.Enum,
    macro: vscode.CompletionItemKind.Snippet, parameter: vscode.CompletionItemKind.Variable,
    local: vscode.CompletionItemKind.Variable, define: vscode.CompletionItemKind.Constant,
    import: vscode.CompletionItemKind.Reference,
};

function md(text: string): vscode.MarkdownString {
    return new vscode.MarkdownString(text);
}

function lineRange(doc: vscode.TextDocument, line: number, endLine: number): vscode.Range {
    const end = Math.min(endLine, doc.lineCount - 1);
    return new vscode.Range(line, 0, end, doc.lineAt(end).text.length);
}

class SourceHelp implements vscode.HoverProvider, vscode.CompletionItemProvider, vscode.DocumentSymbolProvider,
    vscode.DefinitionProvider {
    constructor(private data: Data, private sources: Sources) {}

    // Where the name at a place is defined: in the source, the files it
    // includes, or, for a name they import, a source of the workspace
    // that exports it.
    private async find(doc: vscode.TextDocument, pos: vscode.Position): Promise<Found | undefined> {
        const name = nameAt(doc.lineAt(pos.line).text, pos.character);
        if (!name) {
            return undefined;
        }
        const src = this.sources.forDocument(doc);
        const found = definition(doc.uri.fsPath, src, pos.line, name, includeDirs(doc), this.sources);
        if (found?.sym.kind !== 'import') {
            return found;
        }
        const files = await vscode.workspace.findFiles(SOURCES, '**/node_modules/**', 2000);
        for (const uri of files) {
            const other = this.sources.load(uri.fsPath);
            const sym = other && exported(other, found.sym.name);
            if (sym) {
                return { file: uri.fsPath, src: other, sym };
            }
        }
        return found;
    }

    async provideHover(doc: vscode.TextDocument, pos: vscode.Position): Promise<vscode.Hover | undefined> {
        const tokens = tokenize(doc.lineAt(pos.line).text);
        const index = tokens.findIndex((t) => t.col <= pos.character && pos.character < t.col + t.text.length);
        const token = tokens[index];
        const range = token && new vscode.Range(pos.line, token.col, pos.line, token.col + token.text.length);
        if (token?.kind === 'keyword') {
            const k = keyword(this.data, token.text);
            return k && new vscode.Hover(md(keywordHover(k)), range);
        }
        if (token?.kind !== 'name') {
            return undefined;
        }
        const m = index === statementStart(tokens) ? mnemonic(this.data, token.text) : undefined;
        if (m) {
            return new vscode.Hover(md(mnemonicHover(token.text, m)), range);
        }
        const found = await this.find(doc, pos);
        if (!found) {
            return undefined;
        }
        const file = found.file === doc.uri.fsPath ? undefined : vscode.workspace.asRelativePath(found.file);
        return new vscode.Hover(md(symbolHover(found.sym, found.src.lines[found.sym.line], file)), range);
    }

    provideCompletionItems(doc: vscode.TextDocument, pos: vscode.Position): vscode.CompletionItem[] {
        const context = completionContext(doc.lineAt(pos.line).text, pos.character);
        if (context === 'none') {
            return [];
        }
        const items: vscode.CompletionItem[] = [];
        const statement = context === 'statement';
        for (const [name, k] of Object.entries(this.data.keywords)) {
            if (k.kind === 'unsupported' || (k.kind === 'directive') !== statement) {
                continue;
            }
            const item = new vscode.CompletionItem('.' + name, vscode.CompletionItemKind.Keyword);
            item.detail = k.form || undefined;
            item.documentation = md(k.doc);
            items.push(item);
        }
        const src = this.sources.forDocument(doc);
        if (statement) {
            for (const [name, m] of Object.entries(this.data.mnemonics)) {
                const item = new vscode.CompletionItem(name, vscode.CompletionItemKind.Keyword);
                item.detail = m.description + (m.cpu === '6309' ? ' (6309)' : '');
                items.push(item);
            }
        }
        const symbols = visible(src, pos.line);
        for (const inc of included(doc.uri.fsPath, src, includeDirs(doc), this.sources)) {
            symbols.push(...inc.src.file.symbols, ...collect(inc.src.file, []).filter((s) => s.kind === 'macro'));
        }
        const seen = new Set<string>();
        for (const sym of symbols) {
            if (seen.has(sym.name) || (sym.kind === 'macro') !== statement) {
                continue;
            }
            seen.add(sym.name);
            const item = new vscode.CompletionItem(sym.name, COMPLETION_KINDS[sym.kind]);
            item.detail = KIND_NAMES[sym.kind];
            items.push(item);
        }
        return items;
    }

    provideDocumentSymbols(doc: vscode.TextDocument): vscode.DocumentSymbol[] {
        const convert = (n: OutlineNode): vscode.DocumentSymbol => {
            const select = new vscode.Range(n.line, n.col, n.line, n.col + n.length);
            const symbol = new vscode.DocumentSymbol(
                n.name, n.kind === 'segment' ? '' : KIND_NAMES[n.kind], SYMBOL_KINDS[n.kind],
                lineRange(doc, n.line, n.endLine).union(select), select);
            symbol.children = n.children.map(convert);
            return symbol;
        };
        return outline(this.sources.forDocument(doc)).map(convert);
    }

    async provideDefinition(doc: vscode.TextDocument, pos: vscode.Position): Promise<vscode.Location | undefined> {
        // An .include's file.
        const src = this.sources.forDocument(doc);
        const inc = src.includes.find((i) => i.line === pos.line && i.col <= pos.character
            && pos.character <= i.col + i.length);
        if (inc) {
            const found = included(doc.uri.fsPath, { ...src, includes: [inc] }, includeDirs(doc), this.sources)[0];
            return found && new vscode.Location(vscode.Uri.file(found.file), new vscode.Position(0, 0));
        }
        const found = await this.find(doc, pos);
        return found && new vscode.Location(vscode.Uri.file(found.file),
            new vscode.Position(found.sym.line, found.sym.col));
    }
}

const SECTIONS = ['MEMORY', 'SEGMENTS', 'SYMBOLS', 'FEATURES', 'FILES'];

class ConfigHelp implements vscode.HoverProvider, vscode.CompletionItemProvider, vscode.DocumentSymbolProvider,
    vscode.DefinitionProvider {
    constructor(private data: Data) {}

    private sections(doc: vscode.TextDocument): Section[] {
        return parseConfig(doc.getText());
    }

    provideHover(doc: vscode.TextDocument, pos: vscode.Position): vscode.Hover | undefined {
        const sections = this.sections(doc);
        const at = configAt(sections, pos.line, pos.character);
        if (!at) {
            return undefined;
        }
        const t = at.token;
        const range = new vscode.Range(t.line, t.col, t.line, t.col + t.text.length);
        let text: string | undefined;
        if (t === at.section.name) {
            text = sectionHover(this.data, t.text);
        } else if (at.attribute && t === at.attribute.name) {
            text = attributeHover(this.data, at.section.name.text, t.text);
        } else {
            const entry = configDefinition(sections, pos.line, pos.character);
            text = entry && '```ld69-config\n' + doc.lineAt(entry.name.line).text.trim() + '\n```';
        }
        return text ? new vscode.Hover(md(text), range) : undefined;
    }

    provideCompletionItems(doc: vscode.TextDocument, pos: vscode.Position): vscode.CompletionItem[] {
        const context = configContext(doc.getText(), pos.line, pos.character);
        const item = (label: string, kind: vscode.CompletionItemKind, doc?: string) => {
            const i = new vscode.CompletionItem(label, kind);
            if (doc) {
                i.documentation = md(doc);
            }
            return i;
        };
        switch (context.kind) {
        case 'section':
            return SECTIONS.map((s) => item(s, vscode.CompletionItemKind.Module, this.data.config[s].doc));
        case 'entry':
            return context.section === 'FEATURES' ? [item('STARTADDRESS', vscode.CompletionItemKind.Property)] : [];
        case 'attribute': {
            const attrs = this.data.config[context.section]?.attributes ?? {};
            return Object.entries(attrs).map(([name, a]) => item(name, vscode.CompletionItemKind.Property, a.doc));
        }
        case 'value': {
            const attr = this.data.config[context.section]?.attributes[context.attribute];
            const items = (attr?.values ?? []).map((v) => item(v, vscode.CompletionItemKind.EnumMember));
            if (context.section === 'SEGMENTS' && (context.attribute === 'load' || context.attribute === 'run')) {
                for (const e of entriesOf(this.sections(doc), 'MEMORY')) {
                    items.push(item(e.name.text, vscode.CompletionItemKind.Module));
                }
            }
            return items;
        }
        default:
            return [];
        }
    }

    provideDocumentSymbols(doc: vscode.TextDocument): vscode.DocumentSymbol[] {
        return this.sections(doc).map((s) => {
            const name = s.name;
            const select = new vscode.Range(name.line, name.col, name.line, name.col + name.text.length);
            const section = new vscode.DocumentSymbol(name.text, '', vscode.SymbolKind.Namespace,
                lineRange(doc, name.line, s.endLine), select);
            section.children = s.entries.map((e) => {
                const n = e.name;
                const sel = new vscode.Range(n.line, n.col, n.line, n.col + n.text.length);
                return new vscode.DocumentSymbol(n.text, '', vscode.SymbolKind.Field,
                    lineRange(doc, n.line, e.endLine).union(sel), sel);
            });
            return section;
        });
    }

    provideDefinition(doc: vscode.TextDocument, pos: vscode.Position): vscode.Location | undefined {
        const entry = configDefinition(this.sections(doc), pos.line, pos.character);
        return entry && new vscode.Location(doc.uri, new vscode.Position(entry.name.line, entry.name.col));
    }
}

export function activate(context: vscode.ExtensionContext): void {
    context.subscriptions.push(vscode.workspace.onDidOpenTextDocument(detect));
    vscode.workspace.textDocuments.forEach(detect);

    const data = JSON.parse(fs.readFileSync(context.asAbsolutePath('out/data.json'), 'utf8')) as Data;
    const source = new SourceHelp(data, new Sources());
    const config = new ConfigHelp(data);
    for (const [language, help, triggers] of [['ca69', source, ['.', '@']], ['ld69-config', config, []]] as const) {
        context.subscriptions.push(
            vscode.languages.registerHoverProvider(language, help),
            vscode.languages.registerCompletionItemProvider(language, help, ...triggers),
            vscode.languages.registerDocumentSymbolProvider(language, help),
            vscode.languages.registerDefinitionProvider(language, help),
        );
    }
}

export function deactivate(): void {}
