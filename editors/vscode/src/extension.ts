// The ca69 extension's entry point. Languages, grammars and problem
// matchers are contributed by package.json; this code switches `.cfg`
// files that are ld69 configurations to the ld69-config language.

import * as vscode from 'vscode';
import { isLinkerConfig } from './detect';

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

export function activate(context: vscode.ExtensionContext): void {
    context.subscriptions.push(vscode.workspace.onDidOpenTextDocument(detect));
    vscode.workspace.textDocuments.forEach(detect);
}

export function deactivate(): void {}
