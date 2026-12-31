import type { Metadata } from 'next';
import Link from 'next/link';
import { notFound } from 'next/navigation';
import { Code } from '@/Components/Code';
import { Copy } from '@/Components/Copy';
import { Kind } from '@/Components/Kind';
import { breakDeclaration } from '@/Library/Highlight';
import {
    type Article, type Modifier, type SymbolEntry, type Topic, anchorOf, articles, groups, linkOf, memberTopics, mentionsOf, modifierGroups, modifierMentionsOf, modifierOf, modifierSlugOf,
    modifierWrittenOf, named, slugOf, symbolOf, symbols, writtenOf,
} from '@/Library/Reference';
import { Written } from '@/Library/Render';
import { Site } from '@/Library/Site';
import { source } from '@/Library/Source';

type Props = { params: Promise<{ slug?: string[] }> };

export const dynamicParams = false;
export const generateStaticParams = () => source.generateParams();

export async function generateMetadata({ params }: Props): Promise<Metadata> {
    const page = source.getPage((await params).slug);
    return page ? { title: page.url === '/documentation' ? 'Documentation' : page.data.title, description: page.data.description } : {};
}

function Crumbs({ group, parent, name, slug }: { group?: string; parent?: string; name?: string; slug: string }) {
    return (
        <div className="Crumbs">
            <ol aria-label="Breadcrumbs">
                {name ? <li><Link href="/documentation">{Site.name}</Link></li> : <li>{Site.name}</li>}
                {group && <li><Link href={`/documentation#${group.replace(/ /g, '-')}`}>{group}</Link></li>}
                {parent && <li><Link href={linkOf(parent)}>{parent}</Link></li>}
                {name && <li aria-current="page">{name}</li>}
            </ol>
            <Copy from={`/markdown/${slug}.md`} label="Copy Markdown" words />
        </div>
    );
}

function Head({ eyebrow, title, abstract }: { eyebrow: string; title: string; abstract: string }) {
    return <><p className="Eyebrow">{eyebrow}</p><h1>{title}</h1><p className="Abstract">{abstract}</p></>;
}

function SymbolList({ names }: { names: string[] }) {
    return (
        <dl className="Symbols">
            {names.map(named).map((n) => <div key={n.url}><dt><Kind kind={n.kind} /><Link href={n.url}><code>{n.name}</code></Link></dt><dd>{n.abstract}</dd></div>)}
        </dl>
    );
}

function Group({ id, title, children }: { id?: string; title: string; children: React.ReactNode }) {
    return <section className="Group" id={id}><h3>{title}</h3><div>{children}</div></section>;
}

function Framework() {
    return (
        <article>
            <Crumbs slug="index" />
            <Head eyebrow="Framework" title={Site.name} abstract={Site.abstract} />
            <Platforms />
            <h2 id="Topics">Topics</h2>
            <Group title="Essentials">
                <dl className="Symbols">{articles.map((a) => <div key={a.slug}><dt><Kind kind="Article" /><Link href={`/documentation/${a.slug}`}>{a.title}</Link></dt><dd>{a.abstract}</dd></div>)}</dl>
            </Group>
            {groups.map((g) => <Group key={g.title} id={g.title.replace(/ /g, '-')} title={g.title}><SymbolList names={Object.keys(g.symbols)} /></Group>)}
        </article>
    );
}

const Platforms = () => <ul className="Platforms" aria-label="Availability">{Site.platforms.map((p) => <li key={p.name}>{p.name} <span>{p.state}</span></li>)}</ul>;

function Mentions({ of }: { of: Article[] }) {
    if (of.length === 0) return null;
    return (
        <section className="Mentions">
            <h2>Mentioned in</h2>
            <ul>{of.map((a) => <li key={a.slug}><Kind kind="Article" /><Link href={`/documentation/${a.slug}`}>{a.title}</Link></li>)}</ul>
        </section>
    );
}

async function ModifierPage({ modifier }: { modifier: Modifier }) {
    const written = modifierWrittenOf(modifier.name);
    const topics: Topic[] = written?.front.topics ?? [];
    const listed = new Set(topics.flatMap((t) => t.symbols));
    const beside = Object.keys(modifierGroups.find((g) => g.title === modifier.group)!.symbols).map((n) => `.${n}`).filter((n) => n !== `.${modifier.name}` && !listed.has(n));
    return (
        <article>
            <Crumbs parent="Element" name={modifier.name} slug={modifierSlugOf(modifier.name)} />
            <Head eyebrow={modifier.kind} title={modifier.name} abstract={modifier.abstract} />
            <Platforms />
            <div className="Declarations">
                {modifier.declarations.map((d) => <Code key={d} code={breakDeclaration(d)} lang="cpp" self={modifier.name} />)}
                <p className="Header">Header <code>{symbols.get('Element')!.header}</code></p>
            </div>
            <Mentions of={modifierMentionsOf(modifier.name)} />
            {written && <div className="Written"><Written body={written.body} self={modifier.name} /></div>}
            <h2 id="See-also">See also</h2>
            {topics.map((t) => <Group key={t.title} title={t.title}><SymbolList names={t.symbols} /></Group>)}
            {beside.length > 0 && <Group title={modifier.group}><SymbolList names={beside} /></Group>}
        </article>
    );
}

async function Reference({ symbol }: { symbol: SymbolEntry }) {
    const written = writtenOf(symbol.name);
    const topics: Topic[] = written?.front.topics ?? [];
    const own = memberTopics(symbol);
    const mentions = mentionsOf(symbol.name);
    const listed = new Set(topics.flatMap((t) => t.symbols));
    const beside = Object.keys(groups.find((g) => g.title === symbol.group)!.symbols).filter((n) => n !== symbol.name && !listed.has(n));
    return (
        <article>
            <Crumbs group={symbol.group} name={symbol.name} slug={slugOf(symbol.name)} />
            <Head eyebrow={symbol.kind} title={symbol.name} abstract={symbol.abstract} />
            <Platforms />
            <div className="Declarations">
                {symbol.declarations.map((d) => <Code key={d} code={breakDeclaration(d)} lang="cpp" self={symbol.name} />)}
                <p className="Header">Header <code>{symbol.header}</code></p>
            </div>
            <Mentions of={mentions} />
            {written && <div className="Written"><Written body={written.body} self={symbol.name} /></div>}
            {(topics.length > 0 || own.length > 0) && <h2 id="Topics">Topics</h2>}
            {own.map((t) => (
                <Group key={t.title} title={t.title}>
                    {t.members.map((m, i) => (
                        <div key={i} className="Member" id={anchorOf(m.name)}>{m.declarations.map((d) => <Code key={d} code={breakDeclaration(d)} lang="cpp" self={symbol.name} />)}</div>
                    ))}
                </Group>
            ))}
            {symbol.name === 'Element' && modifierGroups.map((g) => (
                <Group key={g.title} id={g.title.replace(/ /g, '-')} title={g.title}><SymbolList names={Object.keys(g.symbols).map((n) => `.${n}`)} /></Group>
            ))}
            {topics.map((t) => <Group key={t.title} title={t.title}><SymbolList names={t.symbols} /></Group>)}
            {beside.length > 0 && <><h2 id="See-also">See also</h2><Group title={symbol.group}><SymbolList names={beside} /></Group></>}
        </article>
    );
}

export default async function Page({ params }: Props) {
    const slug = (await params).slug?.join('/');
    if (!slug) return <Framework />;
    const article = articles.find((a) => a.slug === slug);
    if (article) {
        return (
            <article>
                <Crumbs name={article.title} slug={article.slug} />
                <Head eyebrow="Article" title={article.title} abstract={article.abstract} />
                <div className="Written"><Written body={article.body} /></div>
            </article>
        );
    }
    const modifier = modifierOf(slug);
    if (modifier) return <ModifierPage modifier={modifier} />;
    const symbol = symbolOf(slug);
    return symbol ? <Reference symbol={symbol} /> : notFound();
}
