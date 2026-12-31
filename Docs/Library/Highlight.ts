import { createCssVariablesTheme, createHighlighter } from 'shiki';
import { linkOf, modifierLinkOf, modifiers, symbols } from './Reference';

const theme = createCssVariablesTheme({ name: 'site', variablePrefix: '--code-' });
const highlighter = createHighlighter({ themes: [theme], langs: ['cpp', 'cmake', 'bash'] });

// Colours a piece of code; a name of the kit in it opens its page.
export async function highlight(code: string, lang: string, self?: string): Promise<string> {
    const shiki = await highlighter;
    return shiki.codeToHtml(code, {
        lang: shiki.getLoadedLanguages().includes(lang) ? lang : 'text',
        theme: 'site',
        transformers: [{
            span(node, _line, _column, _element, token) {
                if (lang !== 'cpp' || /string|comment/.test(String(node.properties.style))) return;
                node.children = node.children.flatMap((child): any[] => {
                    if (child.type !== 'text') return [child];
                    let at = token.offset;
                    return child.value.split(/\b([A-Z]\w*)\b/).filter((part) => part !== '').map((part) => {
                        // After a dot it is a modifier's name, or a field's or a method's of something else.
                        const dotted = code[at - 1] === '.';
                        at += part.length;
                        const url = part === self ? undefined : dotted ? (modifiers.has(part) ? modifierLinkOf(part) : undefined) : symbols.has(part) ? linkOf(part) : undefined;
                        return url ? { type: 'element', tagName: 'a', properties: { href: url }, children: [{ type: 'text', value: part }] } : { type: 'text', value: part };
                    });
                });
            },
        }],
    });
}

// A long signature has an argument on each line, as the site of a framework writes it.
export function breakDeclaration(text: string): string {
    if (text.length <= 76) return text;
    const open = text.indexOf('(');
    if (open < 0) return text;
    const parts: string[] = [];
    let depth = 0;
    let from = open + 1;
    for (let i = open; i < text.length; ++i) {
        const c = text[i];
        if ('(<{['.includes(c)) depth += 1;
        else if (')>}]'.includes(c)) depth -= 1;
        if (c === ',' && depth === 1) {
            parts.push(text.slice(from, i + 1).trim());
            from = i + 1;
        }
        if (depth === 0) {
            parts.push(text.slice(from, i).trim());
            return `${text.slice(0, open + 1)}\n${parts.map((p) => `    ${p}`).join('\n')}\n${text.slice(i)}`;
        }
    }
    return text;
}
