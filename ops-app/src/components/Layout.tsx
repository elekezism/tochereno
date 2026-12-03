import { useEffect, useState } from 'react';
import { NavLink, Outlet, useNavigate } from 'react-router-dom';
import { LayoutGrid, CalendarRange, HardHat, ListChecks, FileText, Receipt, Users, UserRound, BarChart3, Wallet, Settings, Moon, Sun, Plus, Search } from 'lucide-react';
import { useStore } from '../data/store';
import { today } from '../lib/format';
import AssistantPanel from '../assistant/AssistantPanel';
import { useSync } from '../sync/SyncProvider';

const THEME_KEY = 'toche-ops.theme';

export function useTheme(): ['light' | 'dark', (next: 'light' | 'dark', origin?: { x: number; y: number }) => void] {
  const [theme, setTheme] = useState<'light' | 'dark'>(() => {
    try {
      const saved = localStorage.getItem(THEME_KEY);
      if (saved === 'light' || saved === 'dark') return saved;
    } catch { /* ignore */ }
    return window.matchMedia?.('(prefers-color-scheme: dark)').matches ? 'dark' : 'light';
  });
  useEffect(() => {
    document.documentElement.dataset.theme = theme;
    try { localStorage.setItem(THEME_KEY, theme); } catch { /* ignore */ }
  }, [theme]);

  // Circular reveal from the click point, like the reel. Falls back to an instant switch.
  const change = (next: 'light' | 'dark', origin?: { x: number; y: number }) => {
    const doc = document as Document & { startViewTransition?: (cb: () => void) => { ready: Promise<void> } };
    const reduce = window.matchMedia?.('(prefers-reduced-motion: reduce)').matches;
    if (!doc.startViewTransition || reduce) {
      setTheme(next);
      return;
    }
    const x = origin?.x ?? window.innerWidth - 40;
    const y = origin?.y ?? 30;
    const r = Math.hypot(Math.max(x, window.innerWidth - x), Math.max(y, window.innerHeight - y));
    const t = doc.startViewTransition(() => {
      document.documentElement.dataset.theme = next;
      setTheme(next);
    });
    t.ready.then(() => {
      document.documentElement.animate(
        { clipPath: [`circle(0px at ${x}px ${y}px)`, `circle(${r}px at ${x}px ${y}px)`] },
        { duration: 650, easing: 'cubic-bezier(.4,0,.2,1)', pseudoElement: '::view-transition-new(root)' },
      );
    }).catch(() => {});
  };
  return [theme, change];
}

export default function Layout() {
  const { db, saveFailed } = useStore();
  const sync = useSync();
  const [theme, setTheme] = useTheme();
  const navigate = useNavigate();
  const [q, setQ] = useState('');
  const openTasks = db.tasks.filter((t) => t.status !== 'done').length;
  const activeJobs = db.projects.filter((p) => p.stage === 'In progress' || p.stage === 'Punch list').length;
  const unpaid = db.invoices.filter((i) => i.status === 'Sent' || i.status === 'Overdue').length;

  const links = [
    { to: '/', label: 'Studio', icon: LayoutGrid, end: true },
    { to: '/planner', label: 'Planner', icon: CalendarRange },
    { to: '/projects', label: 'Projects', icon: HardHat, count: activeJobs },
    { to: '/tasks', label: 'Tasks', icon: ListChecks, count: openTasks },
    { to: '/estimates', label: 'Estimates', icon: FileText },
    { to: '/invoices', label: 'Invoices', icon: Receipt, count: unpaid },
    { to: '/costs', label: 'Costs', icon: Wallet },
    { to: '/clients', label: 'Clients', icon: UserRound },
    { to: '/team', label: 'Team', icon: Users },
    { to: '/reports', label: 'Reports', icon: BarChart3 },
  ];

  return (
    <div className="app">
      <header className="topbar">
        <div className="brand">
          <div className="brand-mark">T</div>
          <div>
            {db.settings.companyName}
            <small>Ops · {new Date().toLocaleDateString(undefined, { weekday: 'short', day: 'numeric', month: 'short' })}</small>
          </div>
        </div>
        <nav className="nav" aria-label="Main">
          {links.map(({ to, label, icon: Icon, end, count }) => (
            <NavLink key={to} to={to} end={end} className={({ isActive }) => (isActive ? 'active' : '')}>
              <Icon size={14} />
              {label}
              {!!count && <span className="count">{count}</span>}
            </NavLink>
          ))}
        </nav>
        <div className="topbar-right">
          <form
            className="search"
            role="search"
            onSubmit={(e) => {
              e.preventDefault();
              if (q.trim()) navigate(`/search?q=${encodeURIComponent(q.trim())}`);
            }}
          >
            <Search size={14} className="muted" />
            <input placeholder="Search…" value={q} onChange={(e) => setQ(e.target.value)} aria-label="Search" />
          </form>
          <button
            className="btn icon"
            aria-label={theme === 'dark' ? 'Switch to light mode' : 'Switch to dark mode'}
            title="Toggle theme"
            onClick={(e) => setTheme(theme === 'dark' ? 'light' : 'dark', { x: e.clientX, y: e.clientY })}
          >
            {theme === 'dark' ? <Sun size={15} /> : <Moon size={15} />}
          </button>
          <NavLink to="/settings" className="btn icon" aria-label="Settings" title="Settings">
            <Settings size={15} />
          </NavLink>
          <button className="btn primary" onClick={() => navigate(`/planner?new=1&date=${today()}`)}>
            <Plus size={15} /> <span className="label">New booking</span>
          </button>
        </div>
      </header>
      {sync.sheet && (sync.status === 'signin' || sync.status === 'error') && (
        <div className="card row wrap" role="alert" style={{ marginBottom: 14, background: 'var(--warn-bg, var(--bad-bg))', boxShadow: 'none', justifyContent: 'space-between', gap: 10 }}>
          <span><b>Google Sheets sync is paused.</b> {sync.status === 'signin' ? 'Sign in to Google to send and receive changes – your edits are kept here meanwhile.' : sync.detail}</span>
          <button className="btn primary" onClick={() => void sync.reconnect()}>Sign in to Google</button>
        </div>
      )}
      {saveFailed && (
        <div className="card" role="alert" style={{ marginBottom: 14, background: 'var(--bad-bg)', color: 'var(--bad)', boxShadow: 'none' }}>
          <b>Changes aren’t being saved.</b> This browser’s storage is full or blocked. Remove large uploaded documents, or export a backup from Settings before closing the page.
        </div>
      )}
      <main>
        <Outlet />
      </main>
      <AssistantPanel />
    </div>
  );
}
