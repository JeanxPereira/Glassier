// Generated/Symbols.json from the headers: what Glassier/UI.h names, each with its declarations and its public members.
// clang tells which symbols there are, of what kind and where (-extract-api); a declaration's own text is read in the header,
// because clang's drops the default arguments and the names given to types.
import { execFileSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const docs = resolve(dirname(fileURLToPath(import.meta.url)), '..'), root = resolve(docs, '..');
const include = join(root, 'Libraries/Glassier/Include'), app = join(root, 'Libraries/GlassierApp/Include');
const build = process.env.GLASSIER_BUILD ?? join(process.env.LOCALAPPDATA ?? join(process.env.HOME ?? '', '.cache'), 'GlassierBuild');
const clang = process.env.CLANG ?? ['C:/Program Files/LLVM/bin/clang++.exe'].find(existsSync) ?? 'clang++';

const ui = readFileSync(join(include, 'Glassier/UI.h'), 'utf8');
// One name to a line; what a line has several of, or an operator, belongs to another name's page.
const names = [...ui.matchAll(/^using (Glassier|Runtime|Components)::(\w+);/gm)].map((m) => ({ space: m[1], name: m[2] }));
for (const name of ['RunView', 'RunApp', 'Scene', 'ProgramOptions', 'MenuBarExtra', 'Terminate']) names.push({ space: 'App', name });
// The functions it has of its own.
for (const m of ui.matchAll(/^inline [\w:]+ (\w+)\(/gm)) if (names.every((n) => n.name !== m[1])) names.push({ space: 'UI', name: m[1] });

const headers = new Set([...ui.matchAll(/^#include <(Glassier\/(?:(?:Components|Runtime|Platform)\/[\w/]+|Types)\.h)>/gm)].map((m) => join(include, m[1])));
for (const f of readdirSync(join(include, 'Glassier/Runtime'))) if (f.endsWith('.h')) headers.add(join(include, 'Glassier/Runtime', f));
for (const f of ['Alert.h', 'FindNavigator.h', 'HierarchicalColors.h', 'WindowToolbar.h', '../Platform/ShareSheet.h', '../Text/TextFace.h']) headers.add(join(include, 'Glassier/Components', f));
for (const f of ['ViewWindow.h', 'Application.h', 'MenuBarExtra.h']) headers.add(join(app, 'GlassierApp', f));
headers.add(join(include, 'Glassier/UI.h'));

const scratch = mkdtempSync(join(tmpdir(), 'glassier-docs-'));
let graph;
try {
    const out = join(scratch, 'Symbols.json');
    execFileSync(clang, ['-std=c++26', '-extract-api', '-w', '-x', 'c++-header', ...headers, `-I${include}`, `-I${app}`,
        `-I${join(build, 'Tools/SymbolNames/Include')}`,
        ...(process.platform === 'win32' ? ['-DNOMINMAX'] : []), '--product-name=Glassier', '-o', out], { stdio: ['ignore', 'ignore', 'inherit'] });
    graph = JSON.parse(readFileSync(out, 'utf8'));
} finally {
    rmSync(scratch, { recursive: true });
}

const sources = new Map();
const linesOf = (uri) => {
    const path = resolve(root, decodeURIComponent(uri.replace(/^file:\/\/\/?(?=[A-Za-z]:|[^/])/, '')));
    if (!sources.has(path)) sources.set(path, readFileSync(path, 'utf8').split(/\r?\n/));
    return { path, lines: sources.get(path) };
};

// The template's parameters over a declaration, past its comments and its constraints, which are for the compiler.
function templateOver(lines, first) {
    let above = '';
    for (let up = first - 1; up >= Math.max(0, first - 8); --up) {
        above = `${lines[up].replace(/\/\/.*$/, '').trim()} ${above}`;
        const found = /^template\s*<.*?>(?=\s*(?:requires\b|$))/.exec(above.trim());
        if (!found) continue;
        let rest = above.trim().slice(found[0].length);
        for (let before = ''; before !== rest;) {
            before = rest;
            rest = rest.replace(/\([^(){}]*\)|\{[^(){}]*\}/g, '');
        }
        return /^(?:\s|requires\b|&&|\|\|)*$/.test(rest) ? `${found[0]} ` : '';
    }
    return '';
}

// One of the fields a line declares: `float r{}, g{}` is `float g` to g.
function fieldOf(text, name) {
    const parts = [''];
    let depth = 0;
    for (const c of text) {
        if ('<({'.includes(c)) depth += 1;
        if ('>)}'.includes(c)) depth -= 1;
        if (c === ',' && depth === 0) parts.push('');
        else parts[parts.length - 1] += c;
    }
    const type = /^(.*[\s&*>])\w+\s*(?:[={].*)?$/.exec(parts[0].replace(/\s*(?:=|\{\}).*$/, ''))?.[1] ?? '';
    const own = parts.findIndex((part, i) => new RegExp(`${i === 0 ? '[\\s&*>]' : '^\\s*'}${name}\\s*(?:[={]|$)`).test(part));
    return (own <= 0 ? parts[0] : `${type}${parts[own].trim()}`).replace(/([^=\s])\s*\{\}$/, '$1').trim();
}

// A declaration as it is written, to its semicolon or its body.
function declarationOf(symbol) {
    const { path, lines } = linesOf(symbol.location.uri);
    let first = symbol.location.position.line;
    if (!lines[first]?.includes(symbol.names.title.replace(/<.*/, ''))) first -= 1;
    const field = kindOf(symbol).endsWith('Property');
    let text = '', depth = 0;
    scan: for (let i = first; i < lines.length; ++i) {
        for (const c of `${lines[i].replace(/\/\/.*$/, '').trim()} `) {
            // A brace after an equals sign is a value's.
            if (depth === 0 && (c === ';' || (c === '{' && !field && !/=\s*$/.test(text)))) break scan;
            if (c === '(' || c === '{') depth += 1;
            if (c === ')' || c === '}') depth -= 1;
            text += c;
        }
    }
    text = (templateOver(lines, first) + text).replace(/\s+/g, ' ').trim().replace(/^inline /, '').replace(/ && ?$/, '').replace(/\) : \w+_?[({].*$/, ')');
    if (field) text = fieldOf(text, symbol.names.title);
    return { text: text.replace(/\b(?:Glassier|Runtime|Components|App)::/g, ''), file: path.slice(root.length + 1).replaceAll('\\', '/'), line: first + 1 };
}

const kinds = { class: 'Class', struct: 'Structure', enum: 'Enumeration', func: 'Function', method: 'Instance Method', 'type.method': 'Type Method',
    property: 'Instance Property', init: 'Initializer', 'enum.case': 'Case', typealias: 'Type Alias' };
const kindOf = (s) => kinds[s.kind.identifier.replace(/^c\+\+\./, '')] ?? s.kind.displayName;
const inside = (s, path) => s.pathComponents.length === path.length + 1 && path.every((p, i) => s.pathComponents[i] === p);
const told = (s) => s.accessLevel === 'public' && !/^~|^operator|_$|^body$/.test(s.names.title);

const missing = [];
const symbols = names.map(({ space, name }) => {
    // A name of one part may be another's, taken in.
    const paths = space === 'Glassier' ? [[space, name]] : [space, 'Text', 'Platform'].map((part) => ['Glassier', part, name]);
    const at = (path) => graph.symbols.filter((s) => s.pathComponents.join('::') === path.join('::')), path = paths.find((path) => at(path).length > 0) ?? paths[0], found = at(path);
    if (found.length === 0) return missing.push(name), null;
    const kind = kindOf(found[0]), members = new Map();
    if (kind !== 'Function')
        for (const s of graph.symbols.filter((s) => inside(s, path) && told(s))) {
            const d = kindOf(s) === 'Case' ? { text: s.names.title } : declarationOf(s);
            if (/\bDetail::/.test(d.text)) continue;
            const title = s.names.title === name ? name : s.names.title, key = `${kindOf(s)} ${title}`;
            if (!members.has(key)) members.set(key, { name: title, kind: title === name ? 'Initializer' : kindOf(s), declarations: [] });
            if (!members.get(key).declarations.includes(d.text)) members.get(key).declarations.push(d.text);
        }
    const declared = found.map(declarationOf).filter((d) => !/\b(?:ControlOverlay|GlyphScalars)\b/.test(d.text));
    return { name, kind, header: space === 'App' ? declared[0].file.replace(/^.*\/Include\//, '') : 'Glassier/UI.h', file: declared[0].file, line: declared[0].line,
        declarations: [...new Set(declared.map((d) => d.text))], members: [...members.values()] };
}).filter(Boolean);
if (missing.length > 0) throw new Error(`Named by UI.h and not found: ${missing.join(', ')}`);

mkdirSync(join(docs, 'Generated'), { recursive: true });
writeFileSync(join(docs, 'Generated/Symbols.json'), `${JSON.stringify(symbols, null, 1)}\n`);
console.log(`${symbols.length} symbols, ${symbols.reduce((n, s) => n + s.members.length, 0)} members`);
