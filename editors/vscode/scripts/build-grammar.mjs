// Makes syntaxes/ca69.tmLanguage.json from syntaxes/ca69.template.json
// and syntaxes/words.json.
//
// In the template's strings, {{name}} is replaced by the template's
// variable `name` (itself expanded first), or by the words.json list
// `name`, its words joined by |. The variables are then left out.

import { readFileSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const syntaxes = join(here, '..', 'syntaxes');
const template = JSON.parse(readFileSync(join(syntaxes, 'ca69.template.json'), 'utf8'));
const words = JSON.parse(readFileSync(join(syntaxes, 'words.json'), 'utf8'));

const variables = template.variables;
delete template.variables;
template.comment =
    'Made by scripts/build-grammar.mjs from ca69.template.json and words.json; edit those, not this.';

function expand(text, depth = 0) {
    if (depth > 10) {
        throw new Error(`variables nested too deep in: ${text}`);
    }
    return text.replace(/\{\{(\w+)\}\}/g, (_, name) => {
        if (Object.hasOwn(variables, name)) {
            return expand(variables[name], depth + 1);
        }
        if (Object.hasOwn(words, name) && Array.isArray(words[name])) {
            return words[name].join('|');
        }
        throw new Error(`no variable or word list named ${name}`);
    });
}

function walk(value) {
    if (typeof value === 'string') {
        return expand(value);
    }
    if (Array.isArray(value)) {
        return value.map(walk);
    }
    if (value && typeof value === 'object') {
        const out = {};
        for (const [k, v] of Object.entries(value)) {
            out[k] = walk(v);
        }
        return out;
    }
    return value;
}

writeFileSync(join(syntaxes, 'ca69.tmLanguage.json'), JSON.stringify(walk(template), null, 2) + '\n');
