'use client';
import { useState } from 'react';

// Copies a text, or what an address of the site holds. The words are on the button when it has the room for them.
export function Copy({ text, from, label, words }: { text?: string; from?: string; label: string; words?: boolean }) {
    const [done, setDone] = useState(false);
    const copy = async () => {
        await navigator.clipboard.writeText(text ?? (await (await fetch(from!)).text()));
        setDone(true);
        setTimeout(() => setDone(false), 1500);
    };
    return (
        <button type="button" className={words ? 'CopyWords' : 'Copy'} aria-label={done ? 'Copied' : label} onClick={copy}>
            <svg viewBox="0 0 16 16" aria-hidden="true">
                {done
                    ? <path d="M3 8.5 6.5 12 13 4.5" />
                    : <><rect x="5.5" y="5.5" width="8" height="8" rx="2" /><path d="M10.5 5.5v-1a2 2 0 0 0-2-2h-4a2 2 0 0 0-2 2v4a2 2 0 0 0 2 2h1" /></>}
            </svg>
            {words && (done ? 'Copied' : label)}
        </button>
    );
}
