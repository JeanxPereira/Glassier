import { existsSync, readFileSync, readdirSync } from 'node:fs';
import { basename, join } from 'node:path';
import { parse } from 'yaml';

export type Member = { name: string; kind: string; declarations: string[] };
export type SymbolEntry = {
    name: string;
    kind: string;
    header: string;
    file: string;
    line: number;
    declarations: string[];
    members: Member[];
    abstract: string;
    group: string;
};
export type Topic = { title: string; symbols: string[] };
export type Written = { front: Record<string, any>; body: string };

const root = process.cwd();

export function readWritten(path: string): Written | undefined {
    if (!existsSync(path)) return undefined;
    const text = readFileSync(path, 'utf8').replace(/\r\n/g, '\n');
    const front = /^---\n([\s\S]*?)\n---\n/.exec(text);
    return { front: front ? (parse(front[1]) ?? {}) : {}, body: front ? text.slice(front[0].length) : text };
}

type Group = { title: string; symbols: Record<string, string> };

export const groups: Group[] = parse(readFileSync(join(root, 'Content/Reference.yaml'), 'utf8'));

const generated: SymbolEntry[] = JSON.parse(readFileSync(join(root, 'Generated/Symbols.json'), 'utf8'));

export const symbols = new Map<string, SymbolEntry>();
for (const group of groups) {
    for (const [name, abstract] of Object.entries(group.symbols)) {
        const found = generated.find((s) => s.name === name);
        if (!found) throw new Error(`Content/Reference.yaml names ${name}, which the headers do not have`);
        // A view's own state is not for who uses it.
        symbols.set(name, { ...found, members: found.members.filter((m) => m.name !== 'own'), abstract, group: group.title });
    }
}
const missing = generated.filter((s) => !symbols.has(s.name)).map((s) => s.name);
if (missing.length > 0) throw new Error(`Content/Reference.yaml does not have: ${missing.join(', ')}`);

// Element's methods, each with a page of its own under Element's.
export type Modifier = Member & { abstract: string; group: string };
const told: { groups: Group[]; untold: string[] } = parse(readFileSync(join(root, 'Content/Modifiers.yaml'), 'utf8'));
export const modifierGroups = told.groups;
export const modifiers = new Map<string, Modifier>();
{
    const element = symbols.get('Element')!;
    const methods = element.members.filter((m) => m.kind === 'Instance Method');
    for (const group of modifierGroups) {
        for (const [name, abstract] of Object.entries(group.symbols)) {
            const found = methods.find((m) => m.name === name);
            if (!found) throw new Error(`Content/Modifiers.yaml names ${name}, which Element does not have`);
            modifiers.set(name, { ...found, abstract, group: group.title });
        }
    }
    const unnamed = methods.filter((m) => !modifiers.has(m.name) && !told.untold.includes(m.name)).map((m) => m.name);
    if (unnamed.length > 0) throw new Error(`Content/Modifiers.yaml does not have: ${unnamed.join(', ')}`);
    element.members = element.members.filter((m) => m.kind !== 'Instance Method');
}

export const slugOf = (name: string) => name.toLowerCase();
export const linkOf = (name: string) => `/documentation/${slugOf(name)}`;
export const modifierSlugOf = (name: string) => `element/${name.toLowerCase()}`;
export const modifierLinkOf = (name: string) => `/documentation/${modifierSlugOf(name)}`;
export const modifierOf = (slug: string) => [...modifiers.values()].find((m) => modifierSlugOf(m.name) === slug);

// A name of a page's topics: a symbol's, or a modifier's with a dot before it.
export function named(name: string): { name: string; kind: string; abstract: string; url: string } {
    const dotted = name.startsWith('.'), bare = dotted ? name.slice(1) : name;
    const found = dotted ? modifiers.get(bare) : symbols.get(bare);
    if (!found) throw new Error(`A page's topics name ${name}, which is not in the reference`);
    return { name: bare, kind: found.kind, abstract: found.abstract, url: dotted ? modifierLinkOf(bare) : linkOf(bare) };
}

export const symbolOf = (slug: string) => [...symbols.values()].find((s) => slugOf(s.name) === slug);

export type Article = { slug: string; title: string; abstract: string; body: string };

const hyphened = (name: string) => name.replace(/([a-z])([A-Z])/g, '$1-$2').toLowerCase();

export const articles: Article[] = readdirSync(join(root, 'Content/Articles')).map((file) => {
    const { front, body } = readWritten(join(root, 'Content/Articles', file))!;
    return { slug: hyphened(basename(file, '.mdx')), title: front.title, abstract: front.abstract, body };
});

export const writtenOf = (name: string) => readWritten(join(root, 'Content/Reference', `${name}.mdx`));

export const modifierWrittenOf = (name: string) => readWritten(join(root, 'Content/Reference/Element', `${name}.mdx`));
export const modifierMentionsOf = (name: string) => articles.filter((a) => a.body.includes(`.${name}(`));

export const mentionsOf = (name: string) => articles.filter((a) => new RegExp(`\\b${name}\\b`).test(a.body));

const topicOrder: [string, string][] = [
    ['Case', 'Cases'],
    ['Initializer', 'Creating a value'],
    ['Type Method', 'Type methods'],
    ['Instance Property', 'Properties'],
    ['Instance Method', 'Methods'],
    ['Structure', 'Types'],
    ['Enumeration', 'Types'],
    ['Type Alias', 'Types'],
];

export function memberTopics(symbol: SymbolEntry): { title: string; members: Member[] }[] {
    const out: { title: string; members: Member[] }[] = [];
    for (const [kind, title] of topicOrder) {
        const members = symbol.members.filter((m) => m.kind === kind);
        if (members.length === 0) continue;
        const same = out.find((t) => t.title === title);
        if (same) same.members.push(...members);
        else out.push({ title, members });
    }
    return out;
}

export const anchorOf = (member: string) => member.replace(/[^A-Za-z0-9]+/g, '').toLowerCase();
