import { useMemo, useState } from 'react';
import { ChevronLeft, ChevronRight, Pencil, Plus, Trash2, Wallet, Clock } from 'lucide-react';
import { useLookup, useStore } from '../data/store';
import { EXPENSE_CATEGORIES, type Expense, type ExpenseCategory, type TimeEntry } from '../data/types';
import { Avatar, Card, ConfirmDialog, EmptyState, Modal, PageHeader, SelectField, Segmented, TextAreaField, TextField, useToast } from '../components/ui';
import { HBar } from '../components/charts';
import { addDays, fmtDate, fmtMoney, fmtNumber, startOfWeek, today } from '../lib/format';
import { Kpi, NumInput } from './biz/shared';
import { costPerHour, labourCost } from './biz/util';

type Tab = 'expenses' | 'time';

export default function Costs() {
  const { db, remove } = useStore();
  const toast = useToast();
  const projectOf = useLookup('projects');
  const memberOf = useLookup('team');
  const cur = db.settings.currency;
  const money = (n: number) => fmtMoney(n, cur);
  const [tab, setTab] = useState<Tab>('expenses');
  const [projectId, setProjectId] = useState('');
  const [category, setCategory] = useState<'' | ExpenseCategory>('');
  const [from, setFrom] = useState('');
  const [to, setTo] = useState('');
  const [editingExpense, setEditingExpense] = useState<Expense | 'new' | null>(null);
  const [editingTime, setEditingTime] = useState<Partial<TimeEntry> | null>(null);
  const [deleting, setDeleting] = useState<{ kind: 'expenses' | 'timeEntries'; id: string; label: string } | null>(null);
  const [week, setWeek] = useState(startOfWeek(today()));
  const [limit, setLimit] = useState(50);

  const inRange = (d: string) => (!from || d >= from) && (!to || d <= to);
  const expenses = useMemo(
    () => db.expenses.filter((e) => (!projectId || e.projectId === projectId) && (!category || e.category === category) && inRange(e.date)).sort((a, b) => b.date.localeCompare(a.date)),
    // eslint-disable-next-line react-hooks/exhaustive-deps
    [db.expenses, projectId, category, from, to],
  );
  const entries = useMemo(
    () => db.timeEntries.filter((e) => (!projectId || e.projectId === projectId) && inRange(e.date)).sort((a, b) => b.date.localeCompare(a.date)),
    // eslint-disable-next-line react-hooks/exhaustive-deps
    [db.timeEntries, projectId, from, to],
  );
  const expTotal = expenses.reduce((s, e) => s + e.amount, 0);
  const byCat = EXPENSE_CATEGORIES.map((c) => ({ c, v: expenses.filter((e) => e.category === c).reduce((s, e) => s + e.amount, 0) })).sort((a, b) => b.v - a.v);
  const maxCat = Math.max(1, ...byCat.map((x) => x.v));
  const hours = entries.reduce((s, e) => s + e.hours, 0);
  const labour = labourCost(db, entries);
  const filtered = !!(projectId || category || from || to);

  // Week grid
  const weekDays = Array.from({ length: 7 }, (_, i) => addDays(week, i));
  const weekEntries = db.timeEntries.filter((e) => e.date >= week && e.date <= addDays(week, 6) && (!projectId || e.projectId === projectId));
  const gridMembers = db.team.filter((m) => m.active || weekEntries.some((e) => e.memberId === m.id));
  const cell = (mid: string, d: string) => weekEntries.filter((e) => e.memberId === mid && e.date === d).reduce((s, e) => s + e.hours, 0);
  const t = today();

  const projectOptions = (
    <>
      {db.projects.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
    </>
  );

  return (
    <div>
      <PageHeader
        title="Costs"
        subtitle="Expenses and crew time across every project"
        actions={
          <>
            <button className="btn" onClick={() => setEditingTime({ date: t, hours: 8, projectId: projectId || undefined })} disabled={!db.projects.length || !db.team.length}><Clock size={15} /> Log time</button>
            <button className="btn primary" onClick={() => setEditingExpense('new')} disabled={!db.projects.length}><Plus size={15} /> Add expense</button>
          </>
        }
      />

      <div className="kpis">
        <Kpi dark label={filtered ? 'Total cost (filtered)' : 'Total cost'} value={expTotal + labour} format={money} foot="Expenses + labour at cost rates" />
        <Kpi label="Expenses" value={expTotal} format={money} foot={`${expenses.length} receipt${expenses.length === 1 ? '' : 's'}`} />
        <Kpi label="Labour" value={labour} format={money} foot={`${fmtNumber(hours, 1)} h logged`} />
        <Kpi label="Hours logged" value={hours} format={(n) => `${fmtNumber(n, 0)} h`} foot={`${entries.length} time entr${entries.length === 1 ? 'y' : 'ies'}`} />
      </div>

      <div className="toolbar fade-in">
        <div className="biz-tabs">
          <Segmented<Tab> value={tab} onChange={setTab} options={[{ value: 'expenses', label: 'Expenses' }, { value: 'time', label: 'Timesheets' }]} />
        </div>
      </div>

      <Card flat className="filters-card" style={{ marginBottom: 14, padding: 14 }}>
        <div className="filters" style={{ marginBottom: 0 }}>
          <SelectField label="Project" value={projectId} onChange={(e) => setProjectId(e.target.value)}>
            <option value="">All projects</option>
            {projectOptions}
          </SelectField>
          <SelectField label="Category" value={category} onChange={(e) => setCategory(e.target.value as ExpenseCategory | '')} disabled={tab === 'time'}>
            <option value="">All categories</option>
            {EXPENSE_CATEGORIES.map((c) => <option key={c}>{c}</option>)}
          </SelectField>
          <TextField label="From" type="date" value={from} max={to || undefined} onChange={(e) => setFrom(e.target.value)} />
          <TextField label="To" type="date" value={to} min={from || undefined} onChange={(e) => setTo(e.target.value)} />
          <button className="btn" disabled={!filtered} onClick={() => { setProjectId(''); setCategory(''); setFrom(''); setTo(''); }}>Clear</button>
        </div>
      </Card>

      {tab === 'expenses' ? (
        <div className="report-main" style={{ gridTemplateColumns: undefined }}>
          <Card title="Expenses" subtitle={`${expenses.length} item${expenses.length === 1 ? '' : 's'} · ${money(expTotal)}`}>
            {expenses.length === 0 ? (
              <EmptyState icon={<Wallet size={28} />} title={filtered ? 'No expenses match these filters' : 'No expenses yet'} action={!filtered && db.projects.length ? <button className="btn primary" onClick={() => setEditingExpense('new')}><Plus size={14} /> Add expense</button> : undefined} />
            ) : (
              <div className="table-wrap">
                <table className="table">
                  <thead>
                    <tr><th>Date</th><th>Vendor</th><th>Category</th><th>Project</th><th className="right">Amount</th><th /></tr>
                  </thead>
                  <tbody>
                    {expenses.map((e) => (
                      <tr key={e.id}>
                        <td className="nowrap">{fmtDate(e.date)}</td>
                        <td style={{ minWidth: 130 }}><b>{e.vendor || '—'}</b>{e.note && <span className="sub">{e.note}</span>}</td>
                        <td><span className="badge">{e.category}</span></td>
                        <td className="small" style={{ minWidth: 140 }}>{projectOf(e.projectId)?.name ?? '—'}</td>
                        <td className="right num strong nowrap">{money(e.amount)}</td>
                        <td>
                          <div className="row-actions">
                            <button className="btn ghost icon" aria-label="Edit expense" onClick={() => setEditingExpense(e)}><Pencil size={14} /></button>
                            <button className="btn ghost icon danger" aria-label="Delete expense" onClick={() => setDeleting({ kind: 'expenses', id: e.id, label: `${e.vendor || 'expense'} (${money(e.amount)})` })}><Trash2 size={14} /></button>
                          </div>
                        </td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            )}
          </Card>
          <Card title="By category" subtitle={filtered ? 'Filtered expenses' : 'All expenses'}>
            {byCat.map(({ c, v }, i) => (
              <div className="cat-row" key={c}>
                <span className="small">{c}</span>
                <HBar value={v} max={maxCat} accent={i === 0 && v > 0} />
                <span className="num small right" style={{ textAlign: 'right' }}>
                  <b>{money(v)}</b>
                  <span className="sub">{expTotal ? `${Math.round((v / expTotal) * 100)}%` : '0%'}</span>
                </span>
              </div>
            ))}
          </Card>
        </div>
      ) : (
        <>
          <Card
            title="Weekly timesheet"
            subtitle={`${fmtDate(week, { day: 'numeric', month: 'short' })} – ${fmtDate(addDays(week, 6), { day: 'numeric', month: 'short', year: 'numeric' })}${projectId ? ` · ${projectOf(projectId)?.name}` : ''}`}
            action={
              <div className="row">
                <button className="btn icon" aria-label="Previous week" onClick={() => setWeek(addDays(week, -7))}><ChevronLeft size={15} /></button>
                <button className="btn sm" disabled={week === startOfWeek(t)} onClick={() => setWeek(startOfWeek(t))}>This week</button>
                <button className="btn icon" aria-label="Next week" onClick={() => setWeek(addDays(week, 7))}><ChevronRight size={15} /></button>
              </div>
            }
          >
            {gridMembers.length === 0 ? (
              <EmptyState title="No crew members" hint="Add people on the Team page." />
            ) : (
              <div className="table-wrap">
                <table className="table week-grid">
                  <thead>
                    <tr>
                      <th>Crew</th>
                      {weekDays.map((d) => <th key={d} className={`cell ${d === t ? 'today' : ''}`}>{fmtDate(d, { weekday: 'short' })}<span className="sub">{fmtDate(d, { day: 'numeric' })}</span></th>)}
                      <th className="right">Total</th>
                      <th className="right">Capacity</th>
                    </tr>
                  </thead>
                  <tbody>
                    {gridMembers.map((m) => {
                      const tot = weekDays.reduce((s, d) => s + cell(m.id, d), 0);
                      return (
                        <tr key={m.id}>
                          <td style={{ minWidth: 150 }}><div className="row"><Avatar initials={m.initials} /><span className="ellipsis">{m.name}</span></div></td>
                          {weekDays.map((d) => {
                            const h = cell(m.id, d);
                            return (
                              <td key={d} className="cell">
                                <button className={h === 0 ? 'zero' : h > 9 ? 'heavy' : ''} title={`Log time for ${m.name} on ${fmtDate(d)}`} onClick={() => setEditingTime({ memberId: m.id, date: d, hours: 8, projectId: projectId || undefined })} disabled={!db.projects.length}>
                                  {h ? fmtNumber(h, h % 1 ? 1 : 0) : '·'}
                                </button>
                              </td>
                            );
                          })}
                          <td className="right num strong">{fmtNumber(tot, 1)}</td>
                          <td className="right" style={{ minWidth: 110 }}>
                            <div className="inline-bar" style={{ minWidth: 0 }}><HBar value={tot} max={m.weeklyCapacityHours} accent={tot > m.weeklyCapacityHours} /><span className="num">{m.weeklyCapacityHours}</span></div>
                          </td>
                        </tr>
                      );
                    })}
                  </tbody>
                  <tfoot>
                    <tr>
                      <td>Total</td>
                      {weekDays.map((d) => <td key={d} className="cell num">{fmtNumber(weekEntries.filter((e) => e.date === d).reduce((s, e) => s + e.hours, 0), 1)}</td>)}
                      <td className="right num">{fmtNumber(weekEntries.reduce((s, e) => s + e.hours, 0), 1)}</td>
                      <td />
                    </tr>
                  </tfoot>
                </table>
              </div>
            )}
            <p className="hint" style={{ marginTop: 10 }}>Click a cell to log time for that person and day.</p>
          </Card>
          <div style={{ height: 14 }} />
          <Card title="Time entries" subtitle={`${entries.length} entr${entries.length === 1 ? 'y' : 'ies'} · ${fmtNumber(hours, 1)} h · ${money(labour)} labour`}>
            {entries.length === 0 ? (
              <EmptyState icon={<Clock size={28} />} title={filtered ? 'No time entries match these filters' : 'No time logged yet'} />
            ) : (
              <div className="table-wrap">
                <table className="table">
                  <thead><tr><th>Date</th><th>Crew</th><th>Project</th><th className="right">Hours</th><th className="right">Cost</th><th /></tr></thead>
                  <tbody>
                    {entries.slice(0, limit).map((e) => {
                      const m = memberOf(e.memberId);
                      return (
                        <tr key={e.id}>
                          <td className="nowrap">{fmtDate(e.date)}</td>
                          <td className="nowrap"><div className="row"><Avatar initials={m?.initials ?? '?'} /><span>{m?.name ?? 'Unknown'}</span></div></td>
                          <td className="small" style={{ minWidth: 140 }}>{projectOf(e.projectId)?.name ?? '—'}{e.note && <span className="sub">{e.note}</span>}</td>
                          <td className="right num strong">{fmtNumber(e.hours, 1)}</td>
                          <td className="right num">{money(e.hours * costPerHour(m))}</td>
                          <td>
                            <div className="row-actions">
                              <button className="btn ghost icon" aria-label="Edit time entry" onClick={() => setEditingTime(e)}><Pencil size={14} /></button>
                              <button className="btn ghost icon danger" aria-label="Delete time entry" onClick={() => setDeleting({ kind: 'timeEntries', id: e.id, label: `${fmtNumber(e.hours, 1)} h for ${m?.name ?? 'unknown'} on ${fmtDate(e.date)}` })}><Trash2 size={14} /></button>
                            </div>
                          </td>
                        </tr>
                      );
                    })}
                  </tbody>
                </table>
                {entries.length > limit && (
                  <div className="row" style={{ justifyContent: 'center', padding: 10 }}>
                    <span className="hint">Showing {limit} of {entries.length}</span>
                    <button className="btn sm" onClick={() => setLimit(limit + 100)}>Show more</button>
                  </div>
                )}
              </div>
            )}
          </Card>
        </>
      )}

      {editingExpense && <ExpenseModal initial={editingExpense === 'new' ? { projectId: projectId || undefined } : editingExpense} onClose={() => setEditingExpense(null)} />}
      {editingTime && <TimeModal initial={editingTime} onClose={() => setEditingTime(null)} />}
      {deleting && (
        <ConfirmDialog
          title={deleting.kind === 'expenses' ? 'Delete expense?' : 'Delete time entry?'}
          message={`Remove ${deleting.label}? This cannot be undone.`}
          onCancel={() => setDeleting(null)}
          onConfirm={() => {
            remove(deleting.kind, deleting.id);
            toast(deleting.kind === 'expenses' ? 'Expense deleted' : 'Time entry deleted');
            setDeleting(null);
          }}
        />
      )}
    </div>
  );
}

function ExpenseModal({ initial, onClose }: { initial: Partial<Expense>; onClose: () => void }) {
  const { db, create, update } = useStore();
  const toast = useToast();
  const [f, setF] = useState({
    projectId: initial.projectId ?? '',
    category: initial.category ?? ('Materials' as ExpenseCategory),
    vendor: initial.vendor ?? '',
    amount: initial.amount ?? 0,
    date: initial.date ?? today(),
    note: initial.note ?? '',
  });
  const [tried, setTried] = useState(false);
  const errors = { projectId: !f.projectId, vendor: !f.vendor.trim(), amount: !(f.amount > 0), date: !f.date };
  const bad = Object.values(errors).some(Boolean);

  const submit = (e: React.FormEvent) => {
    e.preventDefault();
    setTried(true);
    if (bad) return;
    const row = { projectId: f.projectId, category: f.category, vendor: f.vendor.trim(), amount: Math.round(f.amount * 100) / 100, date: f.date, note: f.note.trim() || undefined };
    if (initial.id) update('expenses', initial.id, row);
    else create('expenses', row);
    toast(initial.id ? 'Expense updated' : 'Expense added');
    onClose();
  };

  return (
    <Modal title={initial.id ? 'Edit expense' : 'Add expense'} onClose={onClose} footer={<><button className="btn" onClick={onClose}>Cancel</button><button className="btn primary" type="submit" form="expense-form">{initial.id ? 'Save' : 'Add expense'}</button></>}>
      <form id="expense-form" className="form-grid" onSubmit={submit} noValidate>
        <SelectField label="Project *" className="full" value={f.projectId} onChange={(e) => setF({ ...f, projectId: e.target.value })} autoFocus>
          <option value="">Choose a project…</option>
          {db.projects.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
        </SelectField>
        {tried && errors.projectId && <div className="error-text full">Pick a project.</div>}
        <SelectField label="Category" value={f.category} onChange={(e) => setF({ ...f, category: e.target.value as ExpenseCategory })}>
          {EXPENSE_CATEGORIES.map((c) => <option key={c}>{c}</option>)}
        </SelectField>
        <TextField label="Vendor *" value={f.vendor} placeholder="e.g. Harbor Lumber" onChange={(e) => setF({ ...f, vendor: e.target.value })} />
        <label className="field">
          <span>Amount *</span>
          <NumInput value={f.amount} min={0} step="0.01" onValue={(n) => setF({ ...f, amount: n })} aria-label="Amount" />
        </label>
        <TextField label="Date *" type="date" value={f.date} onChange={(e) => setF({ ...f, date: e.target.value })} />
        {tried && (errors.vendor || errors.amount || errors.date) && (
          <div className="error-text full">{[errors.vendor && 'Enter the vendor.', errors.amount && 'Amount must be more than 0.', errors.date && 'Pick a date.'].filter(Boolean).join(' ')}</div>
        )}
        <TextAreaField label="Note" className="full" value={f.note} placeholder="Optional — what was it for?" onChange={(e) => setF({ ...f, note: e.target.value })} />
      </form>
    </Modal>
  );
}

function TimeModal({ initial, onClose }: { initial: Partial<TimeEntry>; onClose: () => void }) {
  const { db, create, update } = useStore();
  const toast = useToast();
  const [f, setF] = useState({
    memberId: initial.memberId ?? '',
    projectId: initial.projectId ?? '',
    date: initial.date ?? today(),
    hours: initial.hours ?? 8,
    note: initial.note ?? '',
  });
  const [tried, setTried] = useState(false);
  const errors = { memberId: !f.memberId, projectId: !f.projectId, hours: !(f.hours > 0 && f.hours <= 24), date: !f.date };
  const bad = Object.values(errors).some(Boolean);
  const members = db.team.filter((m) => m.active || m.id === f.memberId);

  const submit = (e: React.FormEvent) => {
    e.preventDefault();
    setTried(true);
    if (bad) return;
    const row = { memberId: f.memberId, projectId: f.projectId, date: f.date, hours: Math.round(f.hours * 4) / 4, note: f.note.trim() || undefined };
    if (initial.id) update('timeEntries', initial.id, row);
    else create('timeEntries', row);
    toast(initial.id ? 'Time entry updated' : `${row.hours} h logged`);
    onClose();
  };

  return (
    <Modal title={initial.id ? 'Edit time entry' : 'Log time'} onClose={onClose} footer={<><button className="btn" onClick={onClose}>Cancel</button><button className="btn primary" type="submit" form="time-form">{initial.id ? 'Save' : 'Log time'}</button></>}>
      <form id="time-form" className="form-grid" onSubmit={submit} noValidate>
        <SelectField label="Crew member *" value={f.memberId} onChange={(e) => setF({ ...f, memberId: e.target.value })} autoFocus>
          <option value="">Choose…</option>
          {members.map((m) => <option key={m.id} value={m.id}>{m.name}</option>)}
        </SelectField>
        <SelectField label="Project *" value={f.projectId} onChange={(e) => setF({ ...f, projectId: e.target.value })}>
          <option value="">Choose…</option>
          {db.projects.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
        </SelectField>
        <TextField label="Date *" type="date" value={f.date} onChange={(e) => setF({ ...f, date: e.target.value })} />
        <label className="field">
          <span>Hours *</span>
          <NumInput value={f.hours} min={0.25} max={24} step="0.25" onValue={(n) => setF({ ...f, hours: n })} aria-label="Hours" />
        </label>
        {tried && bad && (
          <div className="error-text full">{[errors.memberId && 'Pick a crew member.', errors.projectId && 'Pick a project.', errors.date && 'Pick a date.', errors.hours && 'Hours must be between 0.25 and 24.'].filter(Boolean).join(' ')}</div>
        )}
        <TextField label="Note" className="full" value={f.note} placeholder="Optional" onChange={(e) => setF({ ...f, note: e.target.value })} />
      </form>
    </Modal>
  );
}
