const letters: Record<string, [string, string]> = {
    'Function': ['f', 'Method'],
    'Instance Method': ['M', 'Method'],
    'Type Method': ['M', 'Method'],
    'Initializer': ['M', 'Method'],
    'Structure': ['S', 'Type'],
    'Class': ['C', 'Type'],
    'Enumeration': ['E', 'Type'],
    'Type Alias': ['T', 'Type'],
    'Instance Property': ['P', 'Value'],
    'Case': ['K', 'Value'],
};

export function Kind({ kind }: { kind: string }) {
    const [letter, look] = letters[kind] ?? [];
    if (letter) return <span className={`Kind ${look}`} title={kind} aria-hidden="true">{letter}</span>;
    return (
        <svg className="KindPage" viewBox="0 0 16 16" aria-hidden="true">
            {kind === 'Framework'
                ? <><rect x="2.5" y="5.5" width="11" height="8" rx="2" /><path d="M4.5 3.2h7" /></>
                : <><rect x="3" y="2" width="10" height="12" rx="2" /><path d="M5.6 5.5h4.8M5.6 8h4.8M5.6 10.5h2.8" /></>}
        </svg>
    );
}
