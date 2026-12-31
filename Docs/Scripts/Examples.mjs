// The examples of Content/Reference, its folders' too: each is compiled as it is written, and one whose fence says picture="Name" size="320x120" is drawn by
// the kit itself to public/Pictures. An example is a view's structure, the last where there are more, or one expression that is a view; `context` in the page's front matter
// declares what its expressions use. One with a main is a whole program, compiled and not run. `node Scripts/Examples.mjs Name` draws that picture alone, and
// --check compiles and draws nothing.
import { execFileSync, spawn } from 'node:child_process';
import { existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { parse } from 'yaml';

const docs = resolve(dirname(fileURLToPath(import.meta.url)), '..'), root = resolve(docs, '..');
const windows = process.platform === 'win32', preset = windows ? 'windows' : 'linux';
const build = join(process.env.LOCALAPPDATA ?? join(process.env.HOME ?? '', '.cache'), 'GlassierBuild');
const only = process.argv.slice(2).find((a) => !a.startsWith('--')), check = process.argv.includes('--check');

const indent = (text) => text.trimEnd().split('\n').map((l) => (l ? `    ${l}` : l)).join('\n');
const views = [], pictures = [], includes = new Set();
for (const file of readdirSync(join(docs, 'Content/Reference'), { recursive: true }).filter((f) => f.endsWith('.mdx'))) {
    const page = file.slice(0, -4).replace(/[\\/]/g, '_');
    const text = readFileSync(join(docs, 'Content/Reference', file), 'utf8').replace(/\r\n/g, '\n');
    const front = parse(/^---\n([\s\S]*?)\n---\n/.exec(text)?.[1] ?? '') ?? {};
    let count = 0;
    for (const [whole, meta, code] of text.matchAll(/^```cpp(.*)\n([\s\S]*?)^```$/gm)) {
        const line = text.slice(0, text.indexOf(whole)).split('\n').length + 1;
        const at = `#line ${line} "${join(docs, 'Content/Reference', file).replaceAll('\\', '/')}"`;
        // A whole program: its headers stand over the namespaces, and its main is compiled and not run.
        if (/^int main\(/m.test(code)) {
            const inside = code.replace(/^#include .*$/gm, (l) => (includes.add(l), '')).replace(/^using namespace .*$/gm, '');
            views.push(`namespace ${page}${++count} {\n${at}\n${inside}}`);
            continue;
        }
        const space = `${page}${++count}`, own = [...code.matchAll(/^struct (\w+)/gm)].at(-1);
        const body = own ? code : `struct View {\n${indent(front.context ?? '')}\n    Element body() {\n        return\n${at}\n${code.trimEnd()};\n    }\n};\n`;
        views.push(`namespace ${space} {\n${own ? `${at}\n` : ''}${body}}`);
        const picture = /picture="(\w+)"/.exec(meta)?.[1], size = /size="(\d+)x(\d+)"/.exec(meta);
        if (picture) pictures.push({ name: picture, width: size[1], height: size[2], view: `${space}::${own ? own[1] : 'View'}` });
        else pictures.push({ name: '', view: `${space}::${own ? own[1] : 'View'}` });
    }
}
const drawn = pictures.filter((p) => p.name);
const source = `// Written by Scripts/Examples.mjs from the pages of the reference.
#include "../Examples/Examples.h"

#include <format>
#include <string>
#include <vector>
${[...includes].join('\n')}

using namespace Glassier::UI;

${views.join('\n\n')}

std::span<const Example> Examples() {
    static const Example examples[] = {
${drawn.map((p) => `        {"${p.name}", ${p.width}, ${p.height}, [] { return Element(${p.view}{}); }},`).join('\n')}
    };
    return examples;
}
`;
mkdirSync(join(docs, 'Generated'), { recursive: true });
writeFileSync(join(docs, 'Generated/Examples.cpp'), source);

const run = (program, args) => execFileSync(program, args, { cwd: root, stdio: ['ignore', 'pipe', 'inherit'], maxBuffer: 1 << 28 });
// The build tree knows the target once it was configured with the source there.
const known = join(build, 'CMakeFiles/impl-Release.ninja');
if (!existsSync(known) || !readFileSync(known, 'utf8').includes('DocsExamples')) run('cmake', ['--preset', preset]);
try {
    run('cmake', ['--build', '--preset', `${preset}-release`, '--target', 'DocsExamples']);
} catch (error) {
    console.error(String(error.stdout).split('\n').filter((l) => /error:|mdx:.*note:|undefined|fatal/.test(l)).slice(0, 40).join('\n'));
    process.exit(1);
}
console.log(`${views.length} examples compiled`);
if (!check) {
    const program = join(build, 'Docs/Examples', windows ? 'Release/DocsExamples.exe' : 'DocsExamples');
    const codes = await Promise.all(['--light', '--dark'].flatMap((look) => (only ? [['--only', only]] : [['--half', '0'], ['--half', '1']]).map((part) => [look, ...part])).map((words) => new Promise((done) => {
        spawn(program, [join(docs, 'public/Pictures'), ...words], { cwd: root, stdio: ['ignore', 'ignore', 'inherit'] }).on('exit', done);
    })));
    if (codes.some((c) => c !== 0)) process.exit(1);
    console.log(`${only ? 1 : drawn.length} pictures drawn, light and dark`);
}
