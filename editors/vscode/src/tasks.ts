// The cl69 build tasks: what each runs. Nothing here uses VS Code's
// API; extension.ts makes the tasks from it.

import * as path from 'node:path';

// A task of the type cl69, as tasks.json writes one, or as the
// extension detects one.
export interface Cl69Definition {
    type: 'cl69';
    // The source to build, relative to the workspace folder.
    file: string;
    // The linker configuration; without one, the source is only
    // assembled (cl69 -c), unless the task is absolute.
    config?: string;
    // Whether the source is assembled with each .org starting a block
    // (cl69 -A); without a configuration, cl69 then links it with one
    // that places each block at its address.
    absolute?: boolean;
    // More of cl69's options, before the setting ca69.buildArgs'.
    args?: string[];
}

// The cl69 command: in the directory of the setting ca69.toolsPath,
// or else found on PATH.
export function cl69Command(toolsPath: string, platform: string = process.platform): string {
    const name = platform === 'win32' ? 'cl69.exe' : 'cl69';
    return toolsPath ? path.join(toolsPath, name) : name;
}

// cl69's arguments for a task.
export function cl69Args(def: Cl69Definition, buildArgs: string[]): string[] {
    const args = def.absolute ? ['-A'] : [];
    if (def.config) {
        args.push('-C', def.config);
    } else if (!def.absolute) {
        args.push('-c');
    }
    return [...args, ...(def.args ?? []), ...buildArgs, def.file];
}

// A task's name: what it does, and to what.
export function taskName(def: Cl69Definition): string {
    const mode = def.absolute ? ' by its .org blocks' : '';
    if (def.config) {
        return `build ${def.file}${mode} with ${def.config}`;
    }
    return def.absolute ? `build ${def.file}${mode}` : `assemble ${def.file}`;
}

// The tasks detected for a source: assembling it, building it by its
// .org blocks if it has any (`hasOrg`), and building it with each
// configuration. Paths are relative to the workspace folder, with `/`
// between directories, as tasks.json writes them.
export function detectedTasks(file: string, configs: string[], hasOrg = false): Cl69Definition[] {
    const out: Cl69Definition[] = [{ type: 'cl69', file }];
    if (hasOrg) {
        out.push({ type: 'cl69', file, absolute: true });
    }
    for (const config of [...configs].sort()) {
        out.push({ type: 'cl69', file, config });
    }
    return out;
}
