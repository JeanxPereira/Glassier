import Link from 'next/link';
import { Code } from '@/Components/Code';
import { articles, groups, linkOf, symbols } from '@/Library/Reference';
import { Site } from '@/Library/Site';

const sample = `struct CounterView {
    State<int> count = 0;

    Element body() {
        return VStack(Center, 16,
                      Text(std::format("Pressed {} times", *count)),
                      ActionButton("Press", [*this] { count += 1; })
                          .ButtonStyle(GlassProminent));
    }
};`;

const featured = ['Layout', 'Controls', 'Lists and tables', 'Navigation', 'State and data', 'Gestures and motion'];

export default function Home() {
    return (
        <div className="Home">
            <section className="Hero">
                <h1>{Site.name}</h1>
                <p>{Site.abstract}</p>
                <div className="HeroLinks">
                    <Link className="Button" href={`/documentation/${articles[0].slug}`}>Build your first window</Link>
                    <Link className="More" href="/documentation">Browse the documentation</Link>
                </div>
            </section>
            <section className="Feature">
                <div>
                    <h2>Say what is on the screen.</h2>
                    <p>A view is a structure with a body. Change one of its values and the body runs again; only what is different is drawn.</p>
                </div>
                <Code code={sample} lang="cpp" />
            </section>
            <section>
                <h2>Explore the reference</h2>
                <div className="Cards">
                    {groups.filter((g) => featured.includes(g.title)).map((g) => {
                        const names = Object.keys(g.symbols);
                        return (
                            <div key={g.title} className="Card">
                                <h3>{g.title}</h3>
                                <ul>{names.slice(0, 5).map((n) => <li key={n}><Link href={linkOf(n)}><code>{n}</code></Link></li>)}</ul>
                                <Link className="More" href={`/documentation#${g.title.replace(/ /g, '-')}`}>All {names.length}</Link>
                            </div>
                        );
                    })}
                </div>
                <p className="Count">{symbols.size} symbols, read from the library’s headers.</p>
            </section>
        </div>
    );
}
