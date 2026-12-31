import { highlight } from '@/Library/Highlight';
import { Copy } from './Copy';

export async function Code({ code, lang, title, self }: { code: string; lang: string; title?: string; self?: string }) {
    return (
        <div className="Code">
            {title && <p className="CodeTitle">{title}</p>}
            <div dangerouslySetInnerHTML={{ __html: await highlight(code, lang, self) }} />
            <Copy text={code} label="Copy code" />
        </div>
    );
}
