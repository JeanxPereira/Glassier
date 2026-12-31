'use client';
import { useStaticSearch } from 'fumadocs-core/search/client/orama-static';
import { useRouter } from 'next/navigation';
import { useEffect, useMemo, useRef, useState } from 'react';
import type { NavigatorItem } from '@/Library/Navigation';
import { Kind } from './Kind';

type Page = Extract<NavigatorItem, { type: 'page' }>;

// The names that begin as what is typed come before those that only have it, and those before the pages that speak of it.
function rank(pages: Page[], query: string, found: string[]): Page[] {
    const wanted = query.trim().toLowerCase();
    const place = (p: Page) => {
        const name = p.name.toLowerCase();
        if (name === wanted) return 0;
        if (name.startsWith(wanted)) return 1;
        if (name.includes(wanted)) return 2;
        const at = found.indexOf(p.url);
        return at < 0 ? Infinity : 3 + at;
    };
    return pages.map((p) => [place(p), p] as const).filter(([n]) => n < Infinity).sort((a, b) => a[0] - b[0]).map(([, p]) => p).slice(0, 30);
}

export function QuickOpen({ items, onClose }: { items: NavigatorItem[]; onClose: () => void }) {
    const router = useRouter();
    const dialog = useRef<HTMLDialogElement>(null);
    const [at, setAt] = useState(0);
    const { search: query, onSearchChange, data } = useStaticSearch({ from: '/search.json' });
    const pages = useMemo(() => items.flatMap((i): Page[] => i.type !== 'page' ? [] : [
        i,
        // Element's modifiers have pages of their own.
        ...i.members.flatMap((m): Page[] => m.abstract ? [{ type: 'page', name: m.name, url: m.url, kind: m.kind, abstract: m.abstract, members: [] }] : []),
    ]), [items]);

    const found = (data?.items ?? []).flatMap((r) => ('url' in r ? [r.url.split('#')[0]] : []));
    const results = query.trim() ? rank(pages, query, found) : [];
    const chosen = results[Math.min(at, results.length - 1)];

    useEffect(() => { dialog.current?.showModal(); }, []);
    useEffect(() => { dialog.current?.querySelector('[aria-selected="true"]')?.scrollIntoView({ block: 'nearest' }); }, [at]);

    const type = (text: string) => {
        onSearchChange(text);
        setAt(0);
    };
    const go = (page?: Page) => {
        if (!page) return;
        router.push(page.url);
        onClose();
    };
    const key = (e: React.KeyboardEvent) => {
        if (e.key === 'ArrowDown') setAt(Math.min(results.length - 1, at + 1));
        else if (e.key === 'ArrowUp') setAt(Math.max(0, at - 1));
        else if (e.key === 'Enter') go(chosen);
        else return;
        e.preventDefault();
    };

    return (
        <dialog ref={dialog} className="QuickOpen" aria-label="Search the documentation" onClose={onClose} onClick={(e) => e.target === dialog.current && onClose()}>
            <div className="QuickField">
                <svg viewBox="0 0 16 16" aria-hidden="true"><circle cx="7" cy="7" r="4.5" /><path d="m10.4 10.4 3.4 3.4" /></svg>
                <input autoFocus role="combobox" aria-expanded={results.length > 0} aria-controls="QuickResults" placeholder="Search symbols and articles" value={query}
                       onChange={(e) => type(e.target.value)} onKeyDown={key} />
                <kbd>esc</kbd>
            </div>
            {query.trim() !== '' && (
                <div className="QuickBody">
                    <div className="QuickResults" id="QuickResults" role="listbox">
                        {results.length === 0 && <p>No results for “{query}”.</p>}
                        {results.map((p) => (
                            <button key={p.url} type="button" role="option" tabIndex={-1} aria-selected={p === chosen} onPointerMove={() => setAt(results.indexOf(p))} onClick={() => go(p)}>
                                <Kind kind={p.kind} /><span>{p.name}</span>
                            </button>
                        ))}
                    </div>
                    {chosen && (
                        <div className="QuickPreview">
                            <p className="Eyebrow">{chosen.kind}</p>
                            <p className="QuickName">{chosen.name}</p>
                            <p>{chosen.abstract}</p>
                            {chosen.members.length > 0 && <ul>{chosen.members.slice(0, 8).map((m, i) => <li key={i}><Kind kind={m.kind} />{m.name}</li>)}</ul>}
                        </div>
                    )}
                </div>
            )}
        </dialog>
    );
}
