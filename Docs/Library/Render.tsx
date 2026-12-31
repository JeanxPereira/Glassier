import { evaluate } from '@mdx-js/mdx';
import Link from 'next/link';
import type { ReactNode } from 'react';
import * as runtime from 'react/jsx-runtime';
import remarkGfm from 'remark-gfm';
import { Code } from '@/Components/Code';
import { anchorOf, linkOf, modifierLinkOf, modifiers, symbols } from './Reference';

const textOf = (node: ReactNode): string =>
    typeof node === 'string' ? node : Array.isArray(node) ? node.map(textOf).join('') : (node as any)?.props ? textOf((node as any).props.children) : '';

const headingId = (children: ReactNode) => textOf(children).replace(/[^\w ]/g, '').trim().replace(/ +/g, '-');

function Heading({ level, children }: { level: 2 | 3; children?: ReactNode }) {
    const Tag = `h${level}` as 'h2' | 'h3';
    const id = headingId(children);
    return <Tag id={id}><a className="Anchor" href={`#${id}`}>{children}</a></Tag>;
}

// The code's fence tells its language and, after it, the file's name, or the picture of what the code draws.
function Fence({ children, self }: { children?: any; self?: string }) {
    const { className = '', children: text, title, picture, size, alt } = children.props;
    const code = <Code code={String(text).trimEnd()} lang={className.replace('language-', '')} title={title} self={self} />;
    if (!picture) return code;
    const [width, height] = size.split('x').map(Number);
    return <>{code}<Picture src={picture} alt={alt} width={width} height={height} /></>;
}

function Aside({ kind, children }: { kind: string; children?: ReactNode }) {
    return (
        <aside className={`Aside ${kind}`}>
            <p className="AsideLabel">{kind[0].toUpperCase() + kind.slice(1)}</p>
            {children}
        </aside>
    );
}

function Picture({ src, alt, width, height }: { src: string; alt: string; width: number; height: number }) {
    return (
        <figure className="Picture">
            {(['light', 'dark'] as const).map((look) => (
                <img key={look} className={`On-${look}`} src={`/Pictures/${src}-${look}.png`} alt={alt} width={width} height={height} />
            ))}
        </figure>
    );
}

const componentsOf = (self?: string) => ({
    h2: (p: any) => <Heading level={2} {...p} />,
    h3: (p: any) => <Heading level={3} {...p} />,
    pre: (p: any) => <Fence self={self} {...p} />,
    code: ({ children }: any) => {
        const name = String(children), url = name === self ? undefined : symbols.has(name) ? linkOf(name) : modifiers.has(name) ? modifierLinkOf(name) : undefined;
        return url ? <Link href={url}><code>{children}</code></Link> : <code>{children}</code>;
    },
    a: ({ href, children }: any) => <Link href={href}>{children}</Link>,
    Aside,
    Picture,
});

// The words after a fence's language become the code element's properties.
function fenceWords() {
    return (tree: any) => {
        const visit = (node: any) => {
            if (node.type === 'code' && node.meta) node.data = { ...node.data, hProperties: Object.fromEntries([...node.meta.matchAll(/(\w+)="([^"]*)"/g)].map((m) => [m[1], m[2]])) };
            node.children?.forEach(visit);
        };
        visit(tree);
    };
}

export async function Written({ body, self }: { body: string; self?: string }) {
    const { default: Content } = await evaluate(body, { ...(runtime as any), remarkPlugins: [remarkGfm, fenceWords] });
    return <Content components={componentsOf(self) as any} />;
}

export { anchorOf };
