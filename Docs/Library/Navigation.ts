import { anchorOf, modifierLinkOf, modifiers, symbols } from './Reference';
import { source } from './Source';

export type NavigatorItem =
    | { type: 'title'; name: string }
    | { type: 'page'; name: string; url: string; kind: string; abstract: string; members: { name: string; kind: string; url: string; abstract?: string }[] };

// The page tree as the navigator, the quick open and the index of the search want it: flat, with a symbol's members inside it.
export function navigatorItems(): NavigatorItem[] {
    return source.pageTree.children.flatMap((node): NavigatorItem[] => {
        if (node.type === 'separator') return [{ type: 'title', name: String(node.name) }];
        if (node.type !== 'page') return [];
        const page = source.getNodePage(node)!;
        const members = symbols.get(page.data.title)?.members ?? [];
        const paged = page.data.title === 'Element' ? [...modifiers.values()] : [];
        return [{
            type: 'page',
            name: page.data.title,
            url: node.url,
            kind: page.data.kind,
            abstract: page.data.description,
            members: [
                ...members.map((m) => ({ name: m.name, kind: m.kind, url: `${node.url}#${anchorOf(m.name)}` })),
                ...paged.map((m) => ({ name: m.name, kind: m.kind, url: modifierLinkOf(m.name), abstract: m.abstract })),
            ],
        }];
    });
}
