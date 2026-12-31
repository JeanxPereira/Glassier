import { markdownOf, markdownSlugs } from '@/Library/Markdown';

export const dynamic = 'force-static';
export const dynamicParams = false;
export const generateStaticParams = () => markdownSlugs().map((s) => ({ slug: `${s}.md`.split('/') }));

export async function GET(_: Request, { params }: { params: Promise<{ slug: string[] }> }) {
    const text = markdownOf((await params).slug.join('/').replace(/\.md$/, ''));
    return new Response(text ?? 'Not found', { status: text ? 200 : 404, headers: { 'Content-Type': 'text/markdown; charset=utf-8' } });
}
