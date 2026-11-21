import { useMemo, useState } from 'react';
import { useNavigate } from 'react-router-dom';
import { AlertTriangle, Plus, Receipt } from 'lucide-react';
import { useLookup, useStore } from '../data/store';
import type { InvoiceStatus } from '../data/types';
import { Badge, Card, EmptyState, Modal, PageHeader, SelectField, stageTone, useToast } from '../components/ui';
import { addDays, daysBetween, fmtDate, fmtMoney, today } from '../lib/format';
import { FilterPills, Kpi, newLineItem } from './biz/shared';
import { invoiceStatus, invoiceTotal, nextNumber } from './biz/util';

type Filter = 'All' | InvoiceStatus;
const FILTERS: Filter[] = ['All', 'Draft', 'Sent', 'Overdue', 'Paid'];

export default function Invoices() {
  const { db, update } = useStore();
  const clientOf = useLookup('clients');
  const projectOf = useLookup('projects');
  const navigate = useNavigate();
  const toast = useToast();
  const cur = db.settings.currency;
  const money = (n: number) => fmtMoney(n, cur);
  const [filter, setFilter] = useState<Filter>('All');
  const [creating, setCreating] = useState(false);
  const t = today();
  const month = t.slice(0, 7);

  const rows = useMemo(
    () => db.invoices.map((i) => ({ inv: i, status: invoiceStatus(i, t), total: invoiceTotal(i) })).sort((a, b) => b.inv.issueDate.localeCompare(a.inv.issueDate) || b.inv.number.localeCompare(a.inv.number)),
    [db.invoices, t],
  );
  const by = (s: InvoiceStatus) => rows.filter((r) => r.status === s);
  const sumOf = (rs: typeof rows) => rs.reduce((s, r) => s + r.total, 0);
  const open = rows.filter((r) => r.status === 'Sent' || r.status === 'Overdue');
  const overdue = by('Overdue');
  const paidMonth = rows.filter((r) => r.inv.status === 'Paid' && r.inv.paidDate?.startsWith(month));
  const unsynced = rows.filter((r) => r.status === 'Overdue' && r.inv.status !== 'Overdue');
  const shown = filter === 'All' ? rows : by(filter);

  const syncOverdue = () => {
    for (const r of unsynced) update('invoices', r.inv.id, { status: 'Overdue' });
    toast(`${unsynced.length} invoice${unsynced.length === 1 ? '' : 's'} marked overdue`);
  };

  return (
    <div>
      <PageHeader
        title="Invoices"
        subtitle="Bill clients, track what’s owed and what’s been paid"
        actions={
          <button className="btn primary" onClick={() => setCreating(true)} disabled={!db.projects.length} title={db.projects.length ? undefined : 'Create a project first'}>
            <Plus size={15} /> New invoice
          </button>
        }
      />
      <div className="kpis">
        <Kpi dark label="Outstanding" value={sumOf(open)} format={money} foot={`${open.length} unpaid invoice${open.length === 1 ? '' : 's'}`} />
        <Kpi label="Overdue" value={sumOf(overdue)} format={money} foot={overdue.length ? `${overdue.length} past due date` : 'Nothing overdue'} />
        <Kpi label="Paid this month" value={sumOf(paidMonth)} format={money} foot={`${paidMonth.length} payment${paidMonth.length === 1 ? '' : 's'} in ${new Date().toLocaleDateString(undefined, { month: 'long' })}`} />
        <Kpi label="Drafts" value={sumOf(by('Draft'))} format={money} foot={`${by('Draft').length} not sent yet`} />
      </div>

      {unsynced.length > 0 && (
        <div className="note fade-in" style={{ marginBottom: 14, alignItems: 'center' }}>
          <AlertTriangle size={15} style={{ color: 'var(--warn)' }} />
          <span className="grow">{unsynced.length} sent invoice{unsynced.length === 1 ? ' is' : 's are'} past the due date and shown as overdue.</span>
          <button className="btn sm" onClick={syncOverdue}>Mark overdue</button>
        </div>
      )}

      <div className="toolbar fade-in">
        <FilterPills<Filter> value={filter} onChange={setFilter} options={FILTERS.map((f) => ({ value: f, label: f, count: f === 'All' ? rows.length : by(f).length }))} />
        <span className="small muted num">{shown.length} shown · {money(sumOf(shown))}</span>
      </div>

      <Card>
        {shown.length === 0 ? (
          <EmptyState icon={<Receipt size={28} />} title={filter === 'All' ? 'No invoices yet' : `No ${filter.toLowerCase()} invoices`} hint={filter === 'All' ? 'Create one from a project, or from an accepted estimate.' : undefined} />
        ) : (
          <div className="table-wrap">
            <table className="table">
              <thead>
                <tr>
                  <th>Number</th>
                  <th>Client / project</th>
                  <th>Status</th>
                  <th>Issued</th>
                  <th>Due</th>
                  <th className="right">Total</th>
                </tr>
              </thead>
              <tbody>
                {shown.map(({ inv, status, total }) => {
                  const late = status === 'Overdue' ? daysBetween(inv.dueDate, t) : 0;
                  return (
                    <tr key={inv.id} className="clickable" onClick={() => navigate(`/invoices/${inv.id}`)}>
                      <td className="num nowrap muted">{inv.number}</td>
                      <td style={{ minWidth: 200 }}>
                        <a href={`#/invoices/${inv.id}`} className="strong" onClick={(e) => e.preventDefault()}>{clientOf(inv.clientId)?.name ?? 'Unknown client'}</a>
                        <span className="sub">{projectOf(inv.projectId)?.name ?? '—'}</span>
                      </td>
                      <td><Badge tone={stageTone(status)}>{status}</Badge></td>
                      <td className="nowrap">{fmtDate(inv.issueDate)}</td>
                      <td className="nowrap">
                        {fmtDate(inv.dueDate)}
                        {status === 'Paid' && inv.paidDate && <span className="sub">Paid {fmtDate(inv.paidDate)}</span>}
                        {late > 0 && <span className="sub" style={{ color: 'var(--bad)' }}>{late}d late</span>}
                      </td>
                      <td className="right num strong nowrap">{money(total)}</td>
                    </tr>
                  );
                })}
              </tbody>
            </table>
          </div>
        )}
      </Card>
      {creating && <NewInvoiceModal onClose={() => setCreating(false)} onCreated={(id) => navigate(`/invoices/${id}`)} />}
    </div>
  );
}

export function NewInvoiceModal({ onClose, onCreated, presetClientId }: { onClose: () => void; onCreated: (id: string) => void; presetClientId?: string }) {
  const { db, create } = useStore();
  const toast = useToast();
  const clientsWithProjects = db.clients.filter((c) => db.projects.some((p) => p.clientId === c.id));
  const [clientId, setClientId] = useState(presetClientId ?? '');
  const projects = db.projects.filter((p) => p.clientId === clientId);
  const [projectId, setProjectId] = useState(projects.length === 1 ? projects[0]!.id : '');
  const [tried, setTried] = useState(false);

  const submit = (e: React.FormEvent) => {
    e.preventDefault();
    setTried(true);
    if (!clientId || !projectId) return;
    const t = today();
    const inv = create('invoices', {
      number: nextNumber('INV', db.invoices.map((i) => i.number), 2001),
      clientId,
      projectId,
      status: 'Draft',
      lineItems: [newLineItem()],
      taxRate: db.settings.defaultTaxRate,
      issueDate: t,
      dueDate: addDays(t, 30),
    });
    toast(`${inv.number} created`);
    onClose();
    onCreated(inv.id);
  };

  return (
    <Modal
      title="New invoice"
      onClose={onClose}
      footer={
        <>
          <button className="btn" type="button" onClick={onClose}>Cancel</button>
          <button className="btn primary" type="submit" form="new-invoice">Create invoice</button>
        </>
      }
    >
      <form id="new-invoice" className="form-grid" onSubmit={submit} noValidate>
        <SelectField label="Client *" className="full" value={clientId} autoFocus onChange={(e) => {
          setClientId(e.target.value);
          const ps = db.projects.filter((p) => p.clientId === e.target.value);
          setProjectId(ps.length === 1 ? ps[0]!.id : '');
        }}>
          <option value="">Choose a client…</option>
          {clientsWithProjects.map((c) => <option key={c.id} value={c.id}>{c.name}{c.company ? ` · ${c.company}` : ''}</option>)}
        </SelectField>
        {tried && !clientId && <div className="error-text full">Pick a client.</div>}
        <SelectField label="Project *" className="full" value={projectId} onChange={(e) => setProjectId(e.target.value)} disabled={!clientId}>
          <option value="">{clientId ? 'Choose a project…' : 'Pick a client first'}</option>
          {projects.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
        </SelectField>
        {tried && clientId && !projectId && <div className="error-text full">Pick the project this invoice is for.</div>}
        <p className="hint full">Only clients with at least one project are listed. Due date defaults to 30 days; tax rate to {db.settings.defaultTaxRate}%.</p>
      </form>
    </Modal>
  );
}
