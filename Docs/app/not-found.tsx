import Link from 'next/link';

export default function NotFound() {
    return <div className="Lost"><h1>This page can’t be found.</h1><p><Link href="/documentation">Browse the documentation</Link></p></div>;
}
