'use client';
import Link from 'next/link';
import { usePathname } from 'next/navigation';
import { useEffect, useState } from 'react';
import type { NavigatorItem } from '@/Library/Navigation';
import { Site } from '@/Library/Site';
import { Navigator } from './Navigator';
import { QuickOpen } from './QuickOpen';

const looks = ['light', 'dark', 'auto'] as const;

function Appearance() {
    const [look, setLook] = useState('auto');
    useEffect(() => setLook(localStorage.getItem('look') ?? 'auto'), []);
    const choose = (next: string) => {
        setLook(next);
        localStorage.setItem('look', next);
        document.documentElement.dataset.look = next;
    };
    return (
        <div className="Appearance" role="radiogroup" aria-label="Appearance">
            {looks.map((l) => (
                <label key={l}><input type="radio" name="look" checked={look === l} onChange={() => choose(l)} /><span>{l[0].toUpperCase() + l.slice(1)}</span></label>
            ))}
        </div>
    );
}

export function Shell({ items, children }: { items: NavigatorItem[]; children: React.ReactNode }) {
    const documentation = usePathname().startsWith('/documentation');
    const [drawer, setDrawer] = useState(false);
    const [searching, setSearching] = useState(false);

    useEffect(() => {
        const key = (e: KeyboardEvent) => {
            const typing = (e.target as HTMLElement).closest('input, textarea');
            if ((e.key === '/' && !typing) || (e.key === 'k' && (e.ctrlKey || e.metaKey))) {
                e.preventDefault();
                setSearching(true);
            }
            if (e.key === 'Escape') setDrawer(false);
        };
        addEventListener('keydown', key);
        return () => removeEventListener('keydown', key);
    }, []);

    return (
        <>
            <a className="Skip" href="#main">Skip to the content</a>
            <header className="Bar">
                {documentation && (
                    <button type="button" className="BarButton DrawerButton" aria-label="Navigator" aria-expanded={drawer} onClick={() => setDrawer(!drawer)}>
                        <svg viewBox="0 0 18 18"><rect x="2" y="3.5" width="14" height="11" rx="2.5" /><path d="M7 3.5v11" /></svg>
                    </button>
                )}
                <Link className="BarName" href="/">{Site.name}</Link>
                <Link className={documentation ? 'BarLink Current' : 'BarLink'} href="/documentation">Documentation</Link>
                <button type="button" className="BarSearch" aria-label="Search" onClick={() => setSearching(true)}>
                    <svg viewBox="0 0 16 16" aria-hidden="true"><circle cx="7" cy="7" r="4.5" /><path d="m10.4 10.4 3.4 3.4" /></svg><span>Search</span><kbd>/</kbd>
                </button>
            </header>
            <div className={documentation ? 'Body' : undefined}>
                {documentation && <Navigator items={items} open={drawer} onClose={() => setDrawer(false)} />}
                {drawer && <div className="Shade" onClick={() => setDrawer(false)} />}
                <div className="Page">
                    <main id="main">{children}</main>
                    <footer><p>{Site.name} is not made by Apple, nor endorsed by it. macOS is a trademark of Apple Inc.</p><Appearance /></footer>
                </div>
            </div>
            {searching && <QuickOpen items={items} onClose={() => setSearching(false)} />}
        </>
    );
}
