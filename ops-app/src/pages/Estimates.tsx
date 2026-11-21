import { useMemo, useState } from 'react';
import { useNavigate } from 'react-router-dom';
import { FileText, Plus } from 'lucide-react';
import { useLookup, useStore } from '../data/store';
import type { EstimateStatus } from '../data/types';
import { Badge, Card, EmptyState, Modal, PageHeader, SelectField, TextField, stageTone, useToast } from '../components/ui';
import { addDays, fmtDate, fmtMoney, today } from '../lib/format';
import { FilterPills, Kpi, newLineItem } from './biz/shared';
import { invoiceTotal, nextNumber } from './biz/util';

type Filter = 'All' | EstimateStatus;
const FILTERS: Filter[] = ['All', 'Draft', 'Sent', 'Accepted', 'Declined'];

export default function Estimates() {
  const { db } = useStore();
  const clientOf = useLookup('clients');
  const navigate = useNavigate();
  const cur = db.settings.currency;
  const [filter, setFilter] = useState<Filter>('All');
  const [creating, setCreating] = useState(false);
  const t = today();

  const rows = useMemo(
    () => [...db.estimates].sort((a, b) => (b.createdAt === a.createdAt ? b.number.localeCompare(a.number) : b.createdAt.localeCompare(a.createdAt))),
    [db.estimates],
  );
  const shown = filter === 'All' ? rows : rows.filter((e) => e.status === filter);
  const total = (s?: EstimateStatus) => db.estimates.filter((e) => !s || e.status === s).reduce((acc, e) => acc + invoiceTotal(e), 0);
  const count = (s: EstimateStatus) => db.estimates.filter((e) => e.status === s).length;
  const decided = count('Accepted') + count('Declined');
  const money = (n: number) => fmtMoney(n, cur);

  return (
    <div>
      <PageHeader
        title="Estimates"
        subtitle={`${db.estimates.length} estimate${db.estimates.length === 1 ? '' : 's'} · quotes you send before a job is booked`}
        actions={
          <button className="btn primary" onClick={() => setCreating(true)} disabled={!db.clients.length} title={db.clients.length ? undefined : 'Add a client first'}>
            <Plus size={15} /> New estimate
          </button>
        }
      />
      <div className="kpis">
        <Kpi dark label="Open pipeline" value={total('Draft') + total('Sent')} format={money} foot={`${count('Draft') + count('Sent')} draft or sent`} />
        <Kpi label="Awaiting reply" value={total('Sent')} format={money} foot={`${count('Sent')} sent`} />
        <Kpi label="Won" value={total('Accepted')} format={money} foot={`${count('Accepted')} accepted`} />
        <Kpi label="Win rate" value={decided ? (count('Accepted') / decided) * 100 : 0} format={(n) => `${Math.round(n)}%`} foot={decided ? `${decided} decided` : 'No decisions yet'} />
      </div>
      <div className="toolbar fade-in">
        <FilterPills<Filter> value={filter} onChange={setFilter} options={FILTERS.map((f) => ({ value: f, label: f, count: f === 'All' ? db.estimates.length : count(f) }))} />
        <span className="small muted num">{shown.length} shown · {money(shown.reduce((s, e) => s + invoiceTotal(e), 0))}</span>
      </div>
      <Card>
        {shown.length === 0 ? (
          <EmptyState
            icon={<FileText size={28} />}
            title={filter === 'All' ? 'No estimates yet' : `No ${filter.toLowerCase()} estimates`}
            hint={filter === 'All' ? 'Create one to price up a job for a client.' : undefined}
            action={filter === 'All' && db.clients.length ? <button className="btn primary" onClick={() => setCreating(true)}><Plus size={14} /> New estimate</button> : undefined}
          />
        ) : (
          <div className="table-wrap">
            <table className="table">
              <thead>
                <tr>
                  <th>Number</th>
                  <th>Estimate</th>
                  <th>Status</th>
                  <th>Created</th>
                  <th>Valid until</th>
                  <th className="right">Total</th>
                </tr>
              </thead>
              <tbody>
                {shown.map((e) => {
                  const expired = (e.status === 'Sent' || e.status === 'Draft') && e.validUntil < t;
                  return (
                    <tr key={e.id} className="clickable" onClick={() => navigate(`/estimates/${e.id}`)}>
                      <td className="num nowrap muted">{e.number}</td>
                      <td style={{ minWidth: 200 }}>
                        <a href={`#/estimates/${e.id}`} className="strong" onClick={(ev) => ev.preventDefault()}>{e.title || 'Untitled estimate'}</a>
                        <span className="sub">{clientOf(e.clientId)?.name ?? 'Unknown client'}</span>
                      </td>
                      <td><Badge tone={stageTone(e.status)}>{e.status}</Badge></td>
                      <td className="nowrap">{fmtDate(e.createdAt)}</td>
                      <td className="nowrap">
                        {fmtDate(e.validUntil)}
                        {expired && <span className="sub" style={{ color: 'var(--bad)' }}>Expired</span>}
                      </td>
                      <td className="right num strong nowrap">{money(invoiceTotal(e))}</td>
                    </tr>
                  );
                })}
              </tbody>
            </table>
          </div>
        )}
      </Card>
      {creating && <NewEstimateModal onClose={() => setCreating(false)} onCreated={(id) => navigate(`/estimates/${id}`)} />}
    </div>
  );
}

export function NewEstimateModal({ onClose, onCreated, presetClientId }: { onClose: () => void; onCreated: (id: string) => void; presetClientId?: string }) {
  const { db, create } = useStore();
  const toast = useToast();
  const [clientId, setClientId] = useState(presetClientId ?? '');
  const [projectId, setProjectId] = useState('');
  const [title, setTitle] = useState('');
  const [tried, setTried] = useState(false);
  const projects = db.projects.filter((p) => p.clientId === clientId);
  const valid = clientId && title.trim();

  const submit = (e: React.FormEvent) => {
    e.preventDefault();
    setTried(true);
    if (!valid) return;
    const t = today();
    const est = create('estimates', {
      number: nextNumber('EST', db.estimates.map((x) => x.number), 1001),
      clientId,
      projectId: projectId || undefined,
      title: title.trim(),
      status: 'Draft',
      lineItems: [newLineItem()],
      taxRate: db.settings.defaultTaxRate,
      createdAt: t,
      validUntil: addDays(t, 30),
    });
    toast(`${est.number} created`);
    onClose();
    onCreated(est.id);
  };

  return (
    <Modal
      title="New estimate"
      onClose={onClose}
      footer={
        <>
          <button className="btn" type="button" onClick={onClose}>Cancel</button>
          <button className="btn primary" type="submit" form="new-estimate">Create estimate</button>
        </>
      }
    >
      <form id="new-estimate" className="form-grid" onSubmit={submit} noValidate>
        <SelectField label="Client *" className="full" value={clientId} onChange={(e) => { setClientId(e.target.value); setProjectId(''); }} required autoFocus>
          <option value="">Choose a client…</option>
          {db.clients.map((c) => <option key={c.id} value={c.id}>{c.name}{c.company ? ` · ${c.company}` : ''}</option>)}
        </SelectField>
        {tried && !clientId && <div className="error-text full">Pick a client.</div>}
        <SelectField label="Project (optional)" className="full" value={projectId} onChange={(e) => setProjectId(e.target.value)} disabled={!clientId}>
          <option value="">No project yet</option>
          {projects.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
        </SelectField>
        <TextField label="Title *" className="full" placeholder="e.g. Kitchen remodel – cabinets & counters" value={title} onChange={(e) => setTitle(e.target.value)} required />
        {tried && !title.trim() && <div className="error-text full">Give the estimate a title.</div>}
      </form>
    </Modal>
  );
}
