'use client';
import Link from 'next/link';
import { usePathname } from 'next/navigation';
import { useEffect, useRef, useState } from 'react';
import type { NavigatorItem } from '@/Library/Navigation';
import { Kind } from './Kind';

const least = 240;
const most = 480;

function matching(items: NavigatorItem[], filter: string): NavigatorItem[] {
    const wanted = filter.trim().toLowerCase();
    if (!wanted) return items;
    const kept = items.flatMap((item): NavigatorItem[] => {
        if (item.type === 'title') return [item];
        const members = item.members.filter((m) => m.name.toLowerCase().includes(wanted));
        return item.name.toLowerCase().includes(wanted) || members.length > 0 ? [{ ...item, members }] : [];
    });
    return kept.filter((item, i) => item.type === 'page' || kept[i + 1]?.type === 'page');
}

export function Navigator({ items, open, onClose }: { items: NavigatorItem[]; open: boolean; onClose: () => void }) {
    const path = usePathname();
    const [filter, setFilter] = useState('');
    const [opened, setOpened] = useState<Record<string, boolean>>({});
    const [width, setWidth] = useState(300);
    const list = useRef<HTMLDivElement>(null);

    useEffect(() => {
        const row = list.current?.querySelector<HTMLElement>('[aria-current="page"]');
        const box = list.current;
        if (!row || !box) return;
        const top = row.getBoundingClientRect().top - box.getBoundingClientRect().top;
        if (top < 0 || top > box.clientHeight - 40) box.scrollTop += top - box.clientHeight / 3;
    }, [path]);

    const drag = (down: React.PointerEvent<HTMLDivElement>) => {
        const from = down.clientX - width;
        const handle = down.currentTarget;
        handle.setPointerCapture(down.pointerId);
        handle.onpointermove = (e) => setWidth(Math.min(most, Math.max(least, e.clientX - from)));
        handle.onpointerup = () => { handle.onpointermove = null; };
    };
    const resizeByKey = (e: React.KeyboardEvent) => {
        const step = e.key === 'ArrowRight' ? 16 : e.key === 'ArrowLeft' ? -16 : 0;
        if (step) setWidth((w) => Math.min(most, Math.max(least, w + step)));
    };

    const shown = matching(items, filter);
    return (
        <nav className={open ? 'Navigator Open' : 'Navigator'} aria-label="Documentation" style={{ '--navigator': `${width}px` } as React.CSSProperties}>
            <div className="NavigatorList" ref={list}>
                {shown.length === 0 && <p className="NavigatorNone">No names match “{filter}”.</p>}
                {shown.map((item, i) => {
                    if (item.type === 'title') return <p key={i} className="NavigatorTitle">{item.name}</p>;
                    const current = path === item.url;
                    const inside = item.members.some((m) => m.url === path);
                    const out = opened[item.url] ?? (inside || (filter !== '' && item.members.length > 0));
                    return (
                        <div key={item.url}>
                            <div className={current ? 'NavigatorRow Current' : 'NavigatorRow'}>
                                {item.members.length > 0
                                    ? <button type="button" className={out ? 'Triangle Out' : 'Triangle'} aria-expanded={out} aria-label={`Members of ${item.name}`}
                                              onClick={() => setOpened({ ...opened, [item.url]: !out })}><svg viewBox="0 0 10 10"><path d="M3 1.5 7 5 3 8.5" /></svg></button>
                                    : <span className="Triangle" />}
                                <Link href={item.url} aria-current={current ? 'page' : undefined} onClick={onClose}><Kind kind={item.kind} /><span>{item.name}</span></Link>
                            </div>
                            {out && item.members.map((m, j) => (
                                <div key={j} className={m.url === path ? 'NavigatorRow Member Current' : 'NavigatorRow Member'}><Link href={m.url} aria-current={m.url === path ? 'page' : undefined} onClick={onClose}><Kind kind={m.kind} /><span>{m.name}</span></Link></div>
                            ))}
                        </div>
                    );
                })}
            </div>
            <div className="Filter">
                <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M2 4.5h12M4.5 8h7M7 11.5h2" /></svg>
                <input type="search" placeholder="Filter" aria-label="Filter the names" value={filter} onChange={(e) => setFilter(e.target.value)} />
            </div>
            <div className="Resize" role="separator" aria-orientation="vertical" aria-label="Width of the navigator" aria-valuenow={width} aria-valuemin={least}
                 aria-valuemax={most} tabIndex={0} onPointerDown={drag} onKeyDown={resizeByKey} />
        </nav>
    );
}
