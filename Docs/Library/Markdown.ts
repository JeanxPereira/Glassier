import { type Modifier, type SymbolEntry, articles, groups, memberTopics, modifierGroups, modifierOf, modifierSlugOf, modifierWrittenOf, modifiers, symbolOf, symbols, writtenOf } from './Reference';
import { Site } from './Site';

const fence = (lines: string[]) => ['```cpp', ...lines, '```'].join('\n');

// An aside and a picture are words of the site; Markdown has a quotation and its own picture for them.
const plain = (body: string) => body
    .replace(/^```cpp .*picture="(\w+)".*alt="([^"]*)".*\n([\s\S]*?)^```$/gm, '```cpp\n$3```\n\n![$2](/Pictures/$1-light.png)')
    .replace(/<Aside kind="(\w+)">\n([\s\S]*?)\n<\/Aside>/g, (_, kind, text) =>
        [`**${kind[0].toUpperCase()}${kind.slice(1)}**`, '', ...text.split('\n')].map((l) => `> ${l}`.trimEnd()).join('\n'))
    .replace(/<Picture src="(\w+)"[^>]*alt="([^"]*)"[^>]*\/>/g, '![$2](/Pictures/$1-light.png)')
    .trim();

function modifierMarkdown(m: Modifier): string {
    const written = modifierWrittenOf(m.name);
    return [`# ${m.name}`, m.abstract, fence(m.declarations.map((d) => `${d};`)), 'A modifier of [Element](/markdown/element.md).', written && plain(written.body)].filter(Boolean).join('\n\n') + '\n';
}

function symbolMarkdown(s: SymbolEntry): string {
    const written = writtenOf(s.name);
    return [
        `# ${s.name}`,
        s.abstract,
        fence(s.declarations.map((d) => `${d};`)),
        `Header: \`${s.header}\``,
        written && plain(written.body),
        ...memberTopics(s).map((t) => `## ${t.title}\n\n${fence(t.members.flatMap((m) => m.declarations.map((d) => (m.kind === 'Case' ? `${d},` : `${d};`))))}`),
        ...(s.name === 'Element' ? modifierGroups.map((g) => `## ${g.title}\n\n${Object.entries(g.symbols).map(([n, t]) => `- [${n}](/markdown/${modifierSlugOf(n)}.md): ${t}`).join('\n')}`) : []),
    ].filter(Boolean).join('\n\n') + '\n';
}

// A page for who reads it outside the site: another program, or an assistant.
export function markdownOf(slug: string): string | undefined {
    if (slug === 'index') {
        return [`# ${Site.name}`, Site.abstract, '## Essentials', articles.map((a) => `- [${a.title}](/markdown/${a.slug}.md): ${a.abstract}`).join('\n'),
            ...groups.map((g) => `## ${g.title}\n\n${Object.entries(g.symbols).map(([n, t]) => `- [${n}](/markdown/${n.toLowerCase()}.md): ${t}`).join('\n')}`)].join('\n\n') + '\n';
    }
    const article = articles.find((a) => a.slug === slug);
    if (article) return `# ${article.title}\n\n${article.abstract}\n\n${plain(article.body)}\n`;
    const modifier = modifierOf(slug);
    if (modifier) return modifierMarkdown(modifier);
    const symbol = symbolOf(slug);
    return symbol && symbolMarkdown(symbol);
}

export const markdownSlugs = () => ['index', ...articles.map((a) => a.slug), ...[...symbols.keys()].map((n) => n.toLowerCase()), ...[...modifiers.keys()].map(modifierSlugOf)];
