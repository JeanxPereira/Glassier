import { createSearchAPI } from 'fumadocs-core/search/server';
import { articles, modifierWrittenOf, symbols, writtenOf } from '@/Library/Reference';
import { source } from '@/Library/Source';

export const dynamic = 'force-static';

const indexes = source.getPages().map((page) => {
    const symbol = page.data.modifier ? undefined : symbols.get(page.data.title);
    const text = page.data.modifier ? modifierWrittenOf(page.data.title)?.body : symbol ? writtenOf(symbol.name)?.body : articles.find((a) => a.title === page.data.title)?.body;
    return {
        title: page.data.title,
        description: page.data.description,
        content: [page.data.description, text, ...(symbol?.members.map((m) => m.name) ?? [])].filter(Boolean).join('\n'),
        url: page.url,
    };
});

export const GET = createSearchAPI('simple', { indexes }).staticGET;
