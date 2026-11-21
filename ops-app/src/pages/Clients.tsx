import { useMemo, useState } from 'react';
import { useNavigate } from 'react-router-dom';
import { Plus, Search, UserRound } from 'lucide-react';
import { useStore } from '../data/store';
import { Avatar, Badge, Card, EmptyState, PageHeader } from '../components/ui';
import { fmtDate, fmtMoney, initialsOf } from '../lib/format';
import { FilterPills, Kpi } from './biz/shared';
import { ClientModal } from './biz/ClientForm';
import { invoiceTotal, isOpenInvoice } from './biz/util';

type Sort = 'name' | 'value' | 'owed' | 'recent';

export default function Clients() {
  const { db } = useStore();
  const navigate = useNavigate();
  const cur = db.settings.currency;
  const money = (n: number) => fmtMoney(n, cur);
  const [q, setQ] = useState('');
  const [sort, setSort] = useState<Sort>('name');
  const [creating, setCreating] = useState(false);

  const rows = useMemo(
    () =>
      db.clients.map((c) => {
        const projects = db.projects.filter((p) => p.clientId === c.id);
        const invs = db.invoices.filter((i) => i.clientId === c.id);
        return {
          c,
          projects: projects.length,
          active: projects.filter((p) => p.stage === 'In progress' || p.stage === 'Punch list' || p.stage === 'Scheduled').length,
          value: invs.filter((i) => i.status === 'Paid').reduce((s, i) => s + invoiceTotal(i), 0),
          owed: invs.filter(isOpenInvoice).reduce((s, i) => s + invoiceTotal(i), 0),
        };
      }),
    [db],
  );
  const needle = q.trim().toLowerCase();
  const shown = rows
    .filter(({ c }) => !needle || [c.name, c.company, c.email, c.phone, c.address].some((v) => v?.toLowerCase().includes(needle)))
    .sort((a, b) => (sort === 'name' ? a.c.name.localeCompare(b.c.name) : sort === 'value' ? b.value - a.value : sort === 'owed' ? b.owed - a.owed : b.c.createdAt.localeCompare(a.c.createdAt)));
  const totalValue = rows.reduce((s, r) => s + r.value, 0);
  const totalOwed = rows.reduce((s, r) => s + r.owed, 0);

  return (
    <div>
      <PageHeader title="Clients" subtitle={`${db.clients.length} client${db.clients.length === 1 ? '' : 's'}`} actions={<button className="btn primary" onClick={() => setCreating(true)}><Plus size={15} /> New client</button>} />
      <div className="kpis">
        <Kpi dark label="Lifetime revenue" value={totalValue} format={money} foot="Paid invoices, all clients" />
        <Kpi label="Owed to you" value={totalOwed} format={money} foot={`${rows.filter((r) => r.owed > 0).length} client${rows.filter((r) => r.owed > 0).length === 1 ? '' : 's'} with a balance`} />
        <Kpi label="Active clients" value={rows.filter((r) => r.active > 0).length} format={(n) => String(Math.round(n))} foot="Scheduled or on site" />
        <Kpi label="Average lifetime value" value={rows.length ? totalValue / rows.length : 0} format={money} foot="Per client" />
      </div>
      <div className="toolbar fade-in">
        <label className="search-field">
          <Search size={15} className="muted" />
          <input placeholder="Search name, company, email, address…" value={q} onChange={(e) => setQ(e.target.value)} aria-label="Search clients" />
        </label>
        <FilterPills<Sort> value={sort} onChange={setSort} options={[{ value: 'name', label: 'A–Z' }, { value: 'value', label: 'Top value' }, { value: 'owed', label: 'Owes most' }, { value: 'recent', label: 'Newest' }]} />
      </div>
      <Card>
        {shown.length === 0 ? (
          <EmptyState icon={<UserRound size={28} />} title={q ? `No clients match “${q}”` : 'No clients yet'} action={!q ? <button className="btn primary" onClick={() => setCreating(true)}><Plus size={14} /> New client</button> : undefined} />
        ) : (
          <div className="table-wrap">
            <table className="table">
              <thead>
                <tr><th>Client</th><th>Contact</th><th className="right">Projects</th><th className="right">Lifetime value</th><th className="right">Balance owed</th><th>Since</th></tr>
              </thead>
              <tbody>
                {shown.map(({ c, projects, active, value, owed }) => (
                  <tr key={c.id} className="clickable" onClick={() => navigate(`/clients/${c.id}`)}>
                    <td style={{ minWidth: 200 }}>
                      <div className="row">
                        <Avatar initials={initialsOf(c.company || c.name) || '?'} />
                        <div className="grow">
                          <a href={`#/clients/${c.id}`} className="strong" onClick={(e) => e.preventDefault()}>{c.name}</a>
                          <span className="sub">{c.company || c.address || '—'}</span>
                        </div>
                      </div>
                    </td>
                    <td className="small" style={{ minWidth: 160 }}>{c.email || '—'}<span className="sub">{c.phone}</span></td>
                    <td className="right num">{projects}{active > 0 && <span className="sub">{active} active</span>}</td>
                    <td className="right num strong nowrap">{money(value)}</td>
                    <td className="right num nowrap">{owed > 0 ? <Badge tone="warn">{money(owed)}</Badge> : <span className="muted">—</span>}</td>
                    <td className="nowrap small muted">{fmtDate(c.createdAt, { month: 'short', year: 'numeric' })}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
      </Card>
      {creating && <ClientModal onClose={() => setCreating(false)} onSaved={(id) => navigate(`/clients/${id}`)} />}
    </div>
  );
}
