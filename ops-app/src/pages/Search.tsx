import { useEffect, useState, type ReactNode } from 'react';
import { Link, useSearchParams } from 'react-router-dom';
import { ChevronRight, FileText, HardHat, ListChecks, Receipt, Search as SearchIcon, UserRound, Users } from 'lucide-react';
import { useLookup, useStore } from '../data/store';
import { Badge, Card, EmptyState, PageHeader, stageTone } from '../components/ui';
import { fmtDate, fmtMoney, lineItemsTotal } from '../lib/format';
import { matches } from './ops/helpers';
import '../styles/ops.css';

function Hi({ text, q }: { text: string; q: string }) {
  const needle = q.trim();
  if (!needle) return <>{text}</>;
  const i = text.toLowerCase().indexOf(needle.toLowerCase());
  if (i < 0) return <>{text}</>;
  return <>{text.slice(0, i)}<mark>{text.slice(i, i + needle.length)}</mark>{text.slice(i + needle.length)}</>;
}

interface Hit { id: string; to: string; title: string; sub: string; badge?: ReactNode }

export default function Search() {
  const { db } = useStore();
  const client = useLookup('clients');
  const project = useLookup('projects');
  const member = useLookup('team');
  const [params, setParams] = useSearchParams();
  const q = params.get('q') ?? '';
  const [input, setInput] = useState(q);
  useEffect(() => setInput(q), [q]);
  const cur = db.settings.currency;

  const groups: { key: string; label: string; icon: ReactNode; hits: Hit[] }[] = q.trim()
    ? [
        {
          key: 'projects', label: 'Projects', icon: <HardHat size={15} />,
          hits: db.projects.filter((p) => matches(q, p.name, p.address, p.type, p.stage, p.notes, client(p.clientId)?.name)).map((p) => ({ id: p.id, to: `/projects/${p.id}`, title: p.name, sub: `${client(p.clientId)?.name ?? '—'} · ${p.address || p.type}`, badge: <Badge tone={stageTone(p.stage)}>{p.stage}</Badge> })),
        },
        {
          key: 'clients', label: 'Clients', icon: <UserRound size={15} />,
          hits: db.clients.filter((c) => matches(q, c.name, c.company, c.email, c.phone, c.address, c.notes)).map((c) => ({ id: c.id, to: `/clients/${c.id}`, title: c.name, sub: [c.company, c.email, c.phone].filter(Boolean).join(' · ') })),
        },
        {
          key: 'tasks', label: 'Tasks', icon: <ListChecks size={15} />,
          hits: db.tasks.filter((t) => matches(q, t.title, project(t.projectId)?.name)).map((t) => ({ id: t.id, to: `/projects/${t.projectId}?tab=tasks`, title: t.title, sub: `${project(t.projectId)?.name ?? '—'} · due ${fmtDate(t.dueDate)}${t.assigneeId ? ` · ${member(t.assigneeId)?.name ?? ''}` : ''}`, badge: <Badge tone={t.status === 'done' ? 'good' : t.status === 'doing' ? 'dark' : undefined}>{t.status === 'todo' ? 'To do' : t.status === 'doing' ? 'Doing' : 'Done'}</Badge> })),
        },
        {
          key: 'estimates', label: 'Estimates', icon: <FileText size={15} />,
          hits: db.estimates.filter((e) => matches(q, e.number, e.title, client(e.clientId)?.name)).map((e) => ({ id: e.id, to: `/estimates/${e.id}`, title: `${e.number} · ${e.title}`, sub: `${client(e.clientId)?.name ?? '—'} · ${fmtMoney(lineItemsTotal(e.lineItems, e.taxRate).total, cur)}`, badge: <Badge tone={stageTone(e.status)}>{e.status}</Badge> })),
        },
        {
          key: 'invoices', label: 'Invoices', icon: <Receipt size={15} />,
          hits: db.invoices.filter((i) => matches(q, i.number, client(i.clientId)?.name, project(i.projectId)?.name, ...i.lineItems.map((l) => l.description))).map((i) => ({ id: i.id, to: `/invoices/${i.id}`, title: `${i.number} · ${project(i.projectId)?.name ?? ''}`, sub: `${client(i.clientId)?.name ?? '—'} · ${fmtMoney(lineItemsTotal(i.lineItems, i.taxRate).total, cur)} · due ${fmtDate(i.dueDate)}`, badge: <Badge tone={stageTone(i.status)}>{i.status}</Badge> })),
        },
        {
          key: 'team', label: 'Team', icon: <Users size={15} />,
          hits: db.team.filter((m) => matches(q, m.name, m.role, m.trade, m.email, m.phone)).map((m) => ({ id: m.id, to: '/team', title: m.name, sub: `${m.role} · ${m.trade}` })),
        },
      ].filter((g) => g.hits.length)
    : [];
  const total = groups.reduce((s, g) => s + g.hits.length, 0);

  return (
    <div className="ops">
      <PageHeader title="Search" subtitle={q.trim() ? `${total} result${total === 1 ? '' : 's'} for “${q}”` : 'Projects, clients, tasks, estimates, invoices and team'} />
      <form className="o-search-hero fade-in" role="search" onSubmit={(e) => { e.preventDefault(); setParams(input.trim() ? { q: input.trim() } : {}); }}>
        <SearchIcon size={18} className="muted" />
        <input value={input} onChange={(e) => setInput(e.target.value)} placeholder="Search everything…" aria-label="Search everything" autoFocus />
        <button className="btn primary sm" type="submit">Search</button>
      </form>

      {!q.trim() ? (
        <Card><EmptyState icon={<SearchIcon size={28} />} title="Type to search" hint="Try a client name, an address, an invoice number like INV-2031, or a trade." /></Card>
      ) : total === 0 ? (
        <Card><EmptyState icon={<SearchIcon size={28} />} title={`Nothing matches “${q}”`} hint="Check the spelling or try a shorter word." /></Card>
      ) : (
        <div className="grid cols-2 o-stagger" style={{ alignItems: 'start' }}>
          {groups.map((g) => (
            <Card key={g.key} title={<span className="row" style={{ gap: 8 }}><span className="o-icon-chip" style={{ width: 28, height: 28 }}>{g.icon}</span>{g.label}</span>} action={<span className="badge">{g.hits.length}</span>}>
              {g.hits.slice(0, 12).map((h) => (
                <Link key={h.id} to={h.to} className="o-result">
                  <div className="grow">
                    <div className="o-r-title ellipsis small" style={{ fontWeight: 600 }}><Hi text={h.title} q={q} /></div>
                    <div className="tiny muted ellipsis"><Hi text={h.sub} q={q} /></div>
                  </div>
                  {h.badge}
                  <ChevronRight size={15} className="o-chev" />
                </Link>
              ))}
              {g.hits.length > 12 && <div className="tiny muted" style={{ paddingTop: 8 }}>+{g.hits.length - 12} more — refine your search</div>}
            </Card>
          ))}
        </div>
      )}
    </div>
  );
}
