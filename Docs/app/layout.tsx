import '@fontsource-variable/inter';
import '@fontsource-variable/jetbrains-mono';
import type { Metadata } from 'next';
import type { ReactNode } from 'react';
import { Shell } from '@/Components/Shell';
import { navigatorItems } from '@/Library/Navigation';
import { Site } from '@/Library/Site';
import './Style.css';

export const metadata: Metadata = { title: { default: Site.name, template: `%s | ${Site.name}` }, description: Site.abstract };

// The chosen look is on the page before its first frame.
const look = "document.documentElement.dataset.look = localStorage.getItem('look') || 'auto'";

export default function Layout({ children }: { children: ReactNode }) {
    return (
        <html lang="en" data-look="auto" data-scroll-behavior="smooth" suppressHydrationWarning>
            <head><script dangerouslySetInnerHTML={{ __html: look }} /></head>
            <body><Shell items={navigatorItems()}>{children}</Shell></body>
        </html>
    );
}
