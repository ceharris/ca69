// Sources read together: a source and the files it includes, found as
// ca69 finds them. Reading files is left to a Loader, so that the
// extension can give the text of open editors, and the unit tests
// files of their own; nothing here uses VS Code's API.

import * as path from 'node:path';
import { Name, Source, Symbol, resolve } from './source';

export interface Loader {
    // The scanned source of a file, or undefined if there is none.
    load(file: string): Source | undefined;
}

export interface Found {
    file: string;
    src: Source;
    sym: Symbol;
}

// The file an `.include` names: as written if absolute, otherwise in
// the directory of the including file, then of each file around it,
// then in the include directories.
export function findInclude(name: string, including: string[], dirs: string[], loader: Loader): string | undefined {
    if (path.isAbsolute(name)) {
        return loader.load(name) ? name : undefined;
    }
    const candidates = [...including].reverse().map((f) => path.dirname(f)).concat(dirs);
    return candidates.map((d) => path.resolve(d, name)).find((f) => loader.load(f));
}

// The files a source includes, and those they include, each once.
export function included(file: string, src: Source, dirs: string[], loader: Loader): { file: string; src: Source }[] {
    const out: { file: string; src: Source }[] = [];
    const seen = new Set([file]);
    const walk = (stack: string[], from: Source) => {
        for (const inc of from.includes) {
            const found = findInclude(inc.name, stack, dirs, loader);
            if (found && !seen.has(found) && seen.size < 100) {
                seen.add(found);
                const incSrc = loader.load(found)!;
                out.push({ file: found, src: incSrc });
                walk([...stack, found], incSrc);
            }
        }
    };
    walk([file], src);
    return out;
}

// Where a name used on a line of a source is defined: in the source,
// or else in the files it includes. If it is only imported there, the
// import is what is found; the extension then looks for the export.
export function definition(file: string, src: Source, line: number, name: Name, dirs: string[], loader: Loader):
    Found | undefined {
    const here = resolve(src, line, name);
    if (here && here.kind !== 'import') {
        return { file, src, sym: here };
    }
    let imported: Found | undefined = here && { file, src, sym: here };
    if (!name.parts[0].startsWith('@')) {
        for (const inc of included(file, src, dirs, loader)) {
            const sym = resolve(inc.src, 0, { ...name, absolute: true });
            if (sym && sym.kind !== 'import') {
                return { file: inc.file, src: inc.src, sym };
            }
            imported ??= sym && { file: inc.file, src: inc.src, sym };
        }
    }
    return imported;
}
