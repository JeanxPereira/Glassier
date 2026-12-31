import { loader, type StaticSource } from 'fumadocs-core/source';
import { articles, groups, modifierSlugOf, modifiers, slugOf, symbols } from './Reference';
import { Site } from './Site';

type PageData = { title: string; description: string; kind: string; modifier?: boolean };

const files: any[] = [
    { type: 'page', path: 'index.mdx', data: { title: Site.name, description: Site.abstract, kind: 'Framework' } },
    ...articles.map((a) => ({ type: 'page', path: `${a.slug}.mdx`, data: { title: a.title, description: a.abstract, kind: 'Article' } })),
    ...[...symbols.values()].map((s) => ({ type: 'page', path: `${slugOf(s.name)}.mdx`, data: { title: s.name, description: s.abstract, kind: s.kind } })),
    // Not in the tree: the navigator has them inside Element.
    ...[...modifiers.values()].map((m) => ({
        type: 'page', path: `Modifiers/${m.name}.mdx`, slugs: modifierSlugOf(m.name).split('/'), data: { title: m.name, description: m.abstract, kind: m.kind, modifier: true },
    })),
    {
        type: 'meta',
        path: 'meta.json',
        data: {
            title: Site.name,
            pages: [
                'index',
                '---Essentials---',
                ...articles.map((a) => a.slug),
                ...groups.flatMap((g) => [`---${g.title}---`, ...Object.keys(g.symbols).map(slugOf)]),
            ],
        },
    },
];

export const source = loader({ baseUrl: '/documentation', source: { files } as StaticSource<{ pageData: PageData; metaData: { title: string; pages: string[] } }> });
