// The export writes a page's parts in folders on Windows, and the pages ask for them by one name with dots: puts each where it is asked for.
import { existsSync, readdirSync, renameSync, rmSync } from 'node:fs';
import { join, relative, sep } from 'node:path';

const root = 'out';
let moved = 0;

function flatten(folder, parts) {
    for (const entry of readdirSync(parts, { withFileTypes: true })) {
        const path = join(parts, entry.name);
        if (entry.isDirectory()) {
            flatten(folder, path);
            continue;
        }
        renameSync(path, join(folder, relative(folder, path).split(sep).join('.')));
        moved += 1;
    }
}

function walk(folder) {
    for (const entry of readdirSync(folder, { withFileTypes: true })) {
        if (!entry.isDirectory() || entry.name === '_next') continue;
        const path = join(folder, entry.name);
        if (entry.name.startsWith('__next.')) {
            flatten(folder, path);
            rmSync(path, { recursive: true });
        } else walk(path);
    }
}

if (existsSync(root)) walk(root);
console.log(`${moved} parts of pages put in their place`);
