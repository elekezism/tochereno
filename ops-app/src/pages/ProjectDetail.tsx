import { useRef, useState, type ReactNode } from 'react';
import { Link, useNavigate, useParams, useSearchParams } from 'react-router-dom';
import { ArrowLeft, Calendar, Check, Download, FileText, HardHat, MapPin, Pencil, Plus, Trash2, Upload, UserRound } from 'lucide-react';
import { useLookup, useStore } from '../data/store';
import { EXPENSE_CATEGORIES, PROJECT_STAGES, type Booking, type Expense, type ExpenseCategory, type ProjectDocument, type ProjectStage, type Task, type TimeEntry } from '../data/types';
import { Badge, Card, ConfirmDialog, EmptyState, MemberAvatar, Modal, Progress, SelectField, TextField, stageTone, useToast } from '../components/ui';
import { HBar } from '../components/charts';
import { fmtDate, fmtMoney, lineItemsTotal, today } from '../lib/format';
import { costPerHour } from './biz/util';
import ProjectModal from './ops/ProjectModal';
import TaskModal from './ops/TaskModal';
import BookingModal from './ops/BookingModal';
import { PriorityBadge } from './ops/bits';
import { KIND_ICON, bookingHours, fmtHours, fmtKb, projectCosts, sortBookings } from './ops/helpers';
import '../styles/ops.css';

const TABS = ['overview', 'tasks', 'schedule', 'costs', 'invoices', 'documents'] as const;
type Tab = (typeof TABS)[number];
const MAX_UPLOAD = 1024 * 1024;

export default function ProjectDetail() {
  const { id = '' } = useParams();
  const { db, update, remove, create } = useStore();
  const client = useLookup('clients');
  const member = useLookup('team');
  const navigate = useNavigate();
  const toast = useToast();
  const [params, setParams] = useSearchParams();
  const tabParam = params.get('tab') as Tab | null;
  const tab: Tab = tabParam && TABS.includes(tabParam) ? tabParam : 'overview';
  const [editing, setEditing] = useState(false);
  const [confirm, setConfirm] = useState<{ title: string; message: ReactNode; run: () => void } | null>(null);
  const [taskModal, setTaskModal] = useState<{ task?: Task } | null>(null);
  const [bookingModal, setBookingModal] = useState<{ booking?: Booking } | null>(null);
  const [expenseModal, setExpenseModal] = useState(false);
  const [timeModal, setTimeModal] = useState(false);
  const [docKind, setDocKind] = useState<ProjectDocument['kind']>('Drawing');
  const fileRef = useRef<HTMLInputElement>(null);

  const p = db.projects.find((x) => x.id === id);
  const cur = db.settings.currency;
  const t = today();

  if (!p) {
    return (
      <div className="ops">
        <Link to="/projects" className="o-back"><ArrowLeft size={14} /> Projects</Link>
        <Card>
          <EmptyState icon={<HardHat size={28} />} title="This project doesn’t exist" hint="It may have been deleted, or the link is wrong." action={<Link to="/projects" className="btn primary">Back to projects</Link>} />
        </Card>
      </div>
    );
  }

  const c = client(p.clientId);
  const costs = projectCosts(db, p.id);
  const tasks = db.tasks.filter((x) => x.projectId === p.id).sort((a, b) => (a.status === 'done') === (b.status === 'done') ? (a.dueDate < b.dueDate ? -1 : 1) : a.status === 'done' ? 1 : -1);
  const bookings = sortBookings(db.bookings.filter((b) => b.projectId === p.id));
  const expenses = db.expenses.filter((e) => e.projectId === p.id).sort((a, b) => (a.date < b.date ? 1 : -1));
  const entries = db.timeEntries.filter((e) => e.projectId === p.id).sort((a, b) => (a.date < b.date ? 1 : -1));
  const invoices = db.invoices.filter((i) => i.projectId === p.id).sort((a, b) => (a.issueDate < b.issueDate ? 1 : -1));
  const docs = db.documents.filter((d) => d.projectId === p.id).sort((a, b) => (a.uploadedAt < b.uploadedAt ? 1 : -1));
  const setTab = (next: Tab) => setParams(next === 'overview' ? {} : { tab: next }, { replace: true });
  const over = costs.budget > 0 && costs.actual > costs.budget;
  const byCategory = EXPENSE_CATEGORIES.map((cat) => ({ cat, amount: expenses.filter((e) => e.category === cat).reduce((s, e) => s + e.amount, 0) })).filter((x) => x.amount > 0);
  const breakdownMax = Math.max(costs.labour, ...byCategory.map((x) => x.amount), 1);
  const late = p.endDate < t && p.stage !== 'Complete';

  const counts: Partial<Record<Tab, number>> = { tasks: tasks.filter((x) => x.status !== 'done').length, schedule: bookings.filter((b) => b.date >= t).length, costs: expenses.length + entries.length, invoices: invoices.length, documents: docs.length };

  const onFile = (file: File | undefined) => {
    if (!file) return;
    if (file.size > MAX_UPLOAD) {
      toast(`“${file.name}” is ${fmtKb(file.size / 1024)} — the limit is 1 MB`);
      if (fileRef.current) fileRef.current.value = '';
      return;
    }
    const reader = new FileReader();
    reader.onload = () => {
      create('documents', { projectId: p.id, name: file.name, kind: docKind, uploadedAt: t, sizeKb: Math.max(1, Math.round(file.size / 1024)), dataUrl: String(reader.result) });
      toast(`Uploaded ${file.name}`);
      if (fileRef.current) fileRef.current.value = '';
    };
    reader.onerror = () => toast('Could not read that file');
    reader.readAsDataURL(file);
  };

  return (
    <div className="ops">
      <Link to="/projects" className="o-back"><ArrowLeft size={14} /> Projects</Link>

      <Card className="o-pd-card">
        <div className="o-pd-head">
          <div style={{ minWidth: 0 }}>
            <div className="row wrap" style={{ gap: 10 }}>
              <h1>{p.name}</h1>
              <Badge tone={stageTone(p.stage)}>{p.stage}</Badge>
            </div>
            <div className="o-pd-meta">
              <span><UserRound size={13} />{c ? <Link className="o-link" to={`/clients/${c.id}`}>{c.name}{c.company ? ` · ${c.company}` : ''}</Link> : 'No client'}</span>
              {p.address && <span><MapPin size={13} />{p.address}</span>}
              <span><HardHat size={13} />{p.type}</span>
              <span className={late ? 'o-overdue' : ''}><Calendar size={13} />{fmtDate(p.startDate)} → {fmtDate(p.endDate, { day: 'numeric', month: 'short', year: 'numeric' })}{late ? ' · past due' : ''}</span>
              {member(p.managerId) && <span><MemberAvatar id={p.managerId} /> {member(p.managerId)?.name}</span>}
            </div>
          </div>
          <div className="page-actions">
            <button className="btn" onClick={() => setEditing(true)}><Pencil size={14} /> Edit</button>
            <button className="btn danger" onClick={() => setConfirm({ title: 'Delete project?', message: `“${p.name}” and all its bookings, tasks, invoices, costs and documents will be permanently removed.`, run: () => { remove('projects', p.id); toast('Project deleted'); navigate('/projects'); } })}>
              <Trash2 size={14} /> Delete
            </button>
          </div>
        </div>
        <div className="o-pd-controls">
          <SelectField label="Stage" value={p.stage} onChange={(e) => { const s = e.target.value as ProjectStage; update('projects', p.id, { stage: s, ...(s === 'Complete' ? { progress: 100 } : {}) }); toast(`Stage → ${s}`); }}>
            {PROJECT_STAGES.map((s) => <option key={s}>{s}</option>)}
          </SelectField>
          <label className="field">
            <span>Progress · <b className="num" style={{ color: 'var(--ink)' }}>{p.progress}%</b></span>
            <input className="o-range" type="range" min={0} max={100} step={5} value={p.progress} aria-label="Progress" onChange={(e) => update('projects', p.id, { progress: Number(e.target.value) })} />
          </label>
        </div>
      </Card>

      <div className="o-money-tiles o-stagger">
        <Card dark>
          <div className="muted small">Contract value</div>
          <div className="big-num">{fmtMoney(costs.contract, cur)}</div>
          <div className="muted tiny" style={{ marginTop: 6 }}>Invoiced {fmtMoney(costs.invoiced, cur, true)} · {costs.contract ? Math.round((costs.invoiced / costs.contract) * 100) : 0}%</div>
          <div className="o-budget-bar"><span className="o-b-actual" style={{ width: `${Math.min(100, (costs.invoiced / (costs.contract || 1)) * 100)}%` }} /></div>
        </Card>
        <Card>
          <div className="muted small">Cost budget</div>
          <div className="big-num">{fmtMoney(costs.budget, cur)}</div>
          <div className="muted tiny" style={{ marginTop: 6 }}>{costs.budget ? `${Math.round((costs.actual / costs.budget) * 100)}% used` : 'No budget set'}</div>
          <div className="o-budget-bar"><span className={over ? 'o-b-over' : 'o-b-actual'} style={{ width: `${Math.min(100, (costs.actual / (costs.budget || 1)) * 100)}%` }} /></div>
        </Card>
        <Card>
          <div className="muted small">Actual cost</div>
          <div className="big-num" style={over ? { color: 'var(--bad)' } : undefined}>{fmtMoney(costs.actual, cur)}</div>
          <div className="muted tiny" style={{ marginTop: 6 }}>Expenses {fmtMoney(costs.expenses, cur, true)} · labour {fmtMoney(costs.labour, cur, true)} ({fmtHours(costs.hours)})</div>
        </Card>
        <Card>
          <div className="muted small">Margin</div>
          <div className="big-num" style={{ color: costs.margin < 0 ? 'var(--bad)' : undefined }}>{fmtMoney(costs.margin, cur)}</div>
          <div className="tiny" style={{ marginTop: 6 }}><Badge tone={costs.marginPct >= 25 ? 'good' : costs.marginPct >= 10 ? 'warn' : 'bad'}>{Math.round(costs.marginPct)}% of contract</Badge></div>
        </Card>
      </div>

      <div className="o-tabs fade-in" role="tablist">
        {TABS.map((x) => (
          <button key={x} role="tab" aria-selected={tab === x} className={tab === x ? 'on' : ''} onClick={() => setTab(x)}>
            {x[0]!.toUpperCase() + x.slice(1)}
            {counts[x] ? <span className="count">{counts[x]}</span> : null}
          </button>
        ))}
      </div>

      <div className="o-mt" key={tab}>
        {tab === 'overview' && (
          <div className="grid cols-2 o-stagger">
            <Card title="Details">
              <dl className="kv o-kv-wide">
                <dt>Client</dt><dd>{c ? <Link className="o-link" to={`/clients/${c.id}`}>{c.name}</Link> : '—'}</dd>
                {c?.phone && <><dt>Phone</dt><dd><a className="o-link" href={`tel:${c.phone}`}>{c.phone}</a></dd></>}
                {c?.email && <><dt>Email</dt><dd className="ellipsis"><a className="o-link" href={`mailto:${c.email}`}>{c.email}</a></dd></>}
                <dt>Site</dt><dd>{p.address || '—'}</dd>
                <dt>Type</dt><dd>{p.type}</dd>
                <dt>Start</dt><dd>{fmtDate(p.startDate, { weekday: 'short', day: 'numeric', month: 'short', year: 'numeric' })}</dd>
                <dt>Due</dt><dd className={late ? 'o-overdue' : ''}>{fmtDate(p.endDate, { weekday: 'short', day: 'numeric', month: 'short', year: 'numeric' })}</dd>
                <dt>Manager</dt><dd>{member(p.managerId)?.name ?? '—'}</dd>
              </dl>
              {p.notes && <p className="small o-mt" style={{ whiteSpace: 'pre-wrap' }}>{p.notes}</p>}
              <div className="o-mt"><Progress value={p.progress} /></div>
            </Card>
            <Card title="Where the money goes" subtitle={`${fmtMoney(costs.actual, cur)} spent so far`} action={<button className="btn sm" onClick={() => setTab('costs')}>Costs</button>}>
              {costs.actual === 0 && <div className="muted small">No costs logged yet.</div>}
              <div className="list">
                {costs.labour > 0 && (
                  <div className="list-item"><span className="small" style={{ width: 96 }}>Labour</span><HBar value={costs.labour} max={breakdownMax} accent /><span className="num small" style={{ width: 76, textAlign: 'right' }}>{fmtMoney(costs.labour, cur, true)}</span></div>
                )}
                {byCategory.map((x) => (
                  <div className="list-item" key={x.cat}><span className="small" style={{ width: 96 }}>{x.cat}</span><HBar value={x.amount} max={breakdownMax} /><span className="num small" style={{ width: 76, textAlign: 'right' }}>{fmtMoney(x.amount, cur, true)}</span></div>
                ))}
              </div>
            </Card>
            <Card title="Coming up on site" action={<button className="btn sm" onClick={() => setTab('schedule')}>Schedule</button>}>
              {bookings.filter((b) => b.date >= t).length === 0 && <div className="muted small">No upcoming bookings.</div>}
              <div className="list">
                {bookings.filter((b) => b.date >= t).slice(0, 5).map((b) => bookingRow(b))}
              </div>
            </Card>
            <Card title="Open tasks" action={<button className="btn sm" onClick={() => setTab('tasks')}>All tasks</button>}>
              {tasks.filter((x) => x.status !== 'done').length === 0 && <div className="muted small">Nothing open.</div>}
              {tasks.filter((x) => x.status !== 'done').slice(0, 5).map((x) => taskLine(x))}
            </Card>
          </div>
        )}

        {tab === 'tasks' && (
          <Card title="Tasks" subtitle={`${tasks.filter((x) => x.status === 'done').length} of ${tasks.length} done`} action={<button className="btn primary sm" onClick={() => setTaskModal({})}><Plus size={14} /> Add task</button>}>
            {tasks.length === 0 && <EmptyState title="No tasks for this job" />}
            {tasks.map((x) => taskLine(x))}
          </Card>
        )}

        {tab === 'schedule' && (
          <Card title="Crew schedule" subtitle={`${bookings.length} bookings · ${fmtHours(bookings.reduce((s, b) => s + bookingHours(b), 0))}`} action={<button className="btn primary sm" onClick={() => setBookingModal({})}><Plus size={14} /> New booking</button>}>
            {bookings.length === 0 && <EmptyState title="Nothing booked yet" hint="Book crew time for this job." />}
            <div className="list">
              {bookings.map((b) => bookingRow(b))}
            </div>
          </Card>
        )}

        {tab === 'costs' && (
          <div className="grid cols-2 o-stagger">
            <Card title="Expenses" subtitle={`${expenses.length} · ${fmtMoney(costs.expenses, cur)}`} action={<button className="btn primary sm" onClick={() => setExpenseModal(true)}><Plus size={14} /> Add expense</button>}>
              {expenses.length === 0 ? <EmptyState title="No expenses yet" /> : (
                <div className="table-wrap">
                  <table className="table">
                    <thead><tr><th>Date</th><th>Vendor</th><th>Category</th><th className="right">Amount</th><th /></tr></thead>
                    <tbody>
                      {expenses.map((e) => (
                        <tr key={e.id}>
                          <td className="num" style={{ whiteSpace: 'nowrap' }}>{fmtDate(e.date)}</td>
                          <td><div style={{ fontWeight: 500 }}>{e.vendor}</div>{e.note && <div className="tiny muted">{e.note}</div>}</td>
                          <td><Badge>{e.category}</Badge></td>
                          <td className="right num" style={{ fontWeight: 500 }}>{fmtMoney(e.amount, cur)}</td>
                          <td className="right"><button className="btn ghost icon" aria-label="Delete expense" onClick={() => setConfirm({ title: 'Delete expense?', message: `${e.vendor} · ${fmtMoney(e.amount, cur)} on ${fmtDate(e.date)}`, run: () => { remove('expenses', e.id); toast('Expense deleted'); } })}><Trash2 size={14} /></button></td>
                        </tr>
                      ))}
                    </tbody>
                  </table>
                </div>
              )}
            </Card>
            <Card title="Labour" subtitle={`${fmtHours(costs.hours)} · ${fmtMoney(costs.labour, cur)}`} action={<button className="btn primary sm" onClick={() => setTimeModal(true)}><Plus size={14} /> Log hours</button>}>
              {entries.length === 0 ? <EmptyState title="No hours logged yet" /> : (
                <div className="table-wrap">
                  <table className="table">
                    <thead><tr><th>Date</th><th>Who</th><th className="right">Hours</th><th className="right">Cost</th><th /></tr></thead>
                    <tbody>
                      {entries.map((e) => {
                        const m = member(e.memberId);
                        return (
                          <tr key={e.id}>
                            <td className="num" style={{ whiteSpace: 'nowrap' }}>{fmtDate(e.date)}</td>
                            <td><div className="row"><MemberAvatar id={e.memberId} /><span className="ellipsis">{m?.name ?? 'Unknown'}</span></div>{e.note && <div className="tiny muted">{e.note}</div>}</td>
                            <td className="right num">{e.hours}</td>
                            <td className="right num">{fmtMoney(e.hours * costPerHour(m), cur)}</td>
                            <td className="right"><button className="btn ghost icon" aria-label="Delete time entry" onClick={() => setConfirm({ title: 'Delete time entry?', message: `${m?.name ?? 'Unknown'} · ${e.hours}h on ${fmtDate(e.date)}`, run: () => { remove('timeEntries', e.id); toast('Time entry deleted'); } })}><Trash2 size={14} /></button></td>
                          </tr>
                        );
                      })}
                    </tbody>
                  </table>
                </div>
              )}
            </Card>
          </div>
        )}

        {tab === 'invoices' && (
          <Card title="Invoices" subtitle={`${fmtMoney(invoices.filter((i) => i.status === 'Paid').reduce((s, i) => s + lineItemsTotal(i.lineItems, i.taxRate).total, 0), cur)} paid of ${fmtMoney(invoices.reduce((s, i) => s + lineItemsTotal(i.lineItems, i.taxRate).total, 0), cur)} billed`}>
            {invoices.length === 0 ? <EmptyState icon={<FileText size={28} />} title="No invoices for this job" hint="Create invoices from the Invoices page." action={<Link className="btn sm" to="/invoices">Go to invoices</Link>} /> : (
              <div className="table-wrap">
                <table className="table">
                  <thead><tr><th>Number</th><th>Status</th><th>Issued</th><th>Due</th><th className="right">Total</th></tr></thead>
                  <tbody>
                    {invoices.map((i) => (
                      <tr key={i.id} className="clickable" onClick={() => navigate(`/invoices/${i.id}`)}>
                        <td><Link className="o-link" to={`/invoices/${i.id}`} onClick={(e) => e.stopPropagation()} style={{ fontWeight: 600 }}>{i.number}</Link><div className="tiny muted ellipsis" style={{ maxWidth: 260 }}>{i.lineItems[0]?.description}</div></td>
                        <td><Badge tone={stageTone(i.status)}>{i.status}</Badge></td>
                        <td className="num">{fmtDate(i.issueDate)}</td>
                        <td className={`num ${i.status !== 'Paid' && i.dueDate < t ? 'o-overdue' : ''}`}>{fmtDate(i.dueDate)}</td>
                        <td className="right num" style={{ fontWeight: 600 }}>{fmtMoney(lineItemsTotal(i.lineItems, i.taxRate).total, cur)}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            )}
          </Card>
        )}

        {tab === 'documents' && (
          <Card title="Documents" subtitle="Drawings, permits, contracts and photos (up to 1 MB each)">
            <div className="o-upload o-sub-form">
              <select className="select" style={{ width: 'auto' }} value={docKind} onChange={(e) => setDocKind(e.target.value as ProjectDocument['kind'])} aria-label="Document type">
                {(['Drawing', 'Permit', 'Contract', 'Photo', 'Other'] as const).map((k) => <option key={k}>{k}</option>)}
              </select>
              <input ref={fileRef} type="file" id="doc-upload" hidden onChange={(e) => onFile(e.target.files?.[0])} />
              <button className="btn primary sm" onClick={() => fileRef.current?.click()}><Upload size={14} /> Upload file</button>
              <span className="tiny muted">Stored in this browser with the rest of your data.</span>
            </div>
            {docs.length === 0 ? <EmptyState title="No documents yet" /> : (
              <div className="list o-mt">
                {docs.map((d) => (
                  <div key={d.id} className="o-file-row">
                    <span className="o-icon-chip"><FileText size={15} /></span>
                    <div className="grow">
                      <div className="ellipsis small" style={{ fontWeight: 500 }}>{d.name}</div>
                      <div className="tiny muted">{d.kind} · {fmtDate(d.uploadedAt)} · {fmtKb(d.sizeKb)}</div>
                    </div>
                    {d.dataUrl ? <a className="btn ghost icon" href={d.dataUrl} download={d.name} aria-label={`Download ${d.name}`}><Download size={14} /></a> : <span className="tiny muted" title="Sample record without a file">No file</span>}
                    <button className="btn ghost icon" aria-label={`Delete ${d.name}`} onClick={() => setConfirm({ title: 'Delete document?', message: `“${d.name}” will be removed.`, run: () => { remove('documents', d.id); toast('Document deleted'); } })}><Trash2 size={14} /></button>
                  </div>
                ))}
              </div>
            )}
          </Card>
        )}
      </div>

      {editing && <ProjectModal project={p} onClose={() => setEditing(false)} />}
      {taskModal && <TaskModal task={taskModal.task} initial={{ projectId: p.id }} onClose={() => setTaskModal(null)} />}
      {bookingModal && <BookingModal booking={bookingModal.booking} initial={{ projectId: p.id, date: p.startDate > t ? p.startDate : t, title: '' }} onClose={() => setBookingModal(null)} />}
      {expenseModal && <ExpenseModal projectId={p.id} onClose={() => setExpenseModal(false)} />}
      {timeModal && <TimeModal projectId={p.id} onClose={() => setTimeModal(false)} />}
      {confirm && <ConfirmDialog title={confirm.title} message={confirm.message} onCancel={() => setConfirm(null)} onConfirm={() => { confirm.run(); setConfirm(null); }} />}
    </div>
  );

  function taskLine(task: Task) {
    const overdue = task.status !== 'done' && task.dueDate < t;
    return (
      <div key={task.id} className={`o-task-line ${task.status === 'done' ? 'done' : ''}`}>
        <button className={`o-check ${task.status === 'done' ? 'on' : ''}`} aria-label={task.status === 'done' ? 'Mark as to do' : 'Mark as done'} onClick={() => update('tasks', task.id, { status: task.status === 'done' ? 'todo' : 'done' })}>
          {task.status === 'done' && <Check size={13} />}
        </button>
        <button className="grow o-t-title ellipsis small" style={{ background: 'none', border: 0, padding: 0, textAlign: 'left', cursor: 'pointer', fontWeight: 500 }} onClick={() => setTaskModal({ task })}>{task.title}</button>
        {task.status === 'doing' && <Badge tone="dark">Doing</Badge>}
        <PriorityBadge p={task.priority} />
        <span className={`tiny num ${overdue ? 'o-overdue' : 'muted'}`} style={{ whiteSpace: 'nowrap', fontWeight: overdue ? 600 : 400 }}>{fmtDate(task.dueDate)}</span>
        <MemberAvatar id={task.assigneeId} />
      </div>
    );
  }

  function bookingRow(b: Booking) {
    const Icon = KIND_ICON[b.kind];
    return (
      <button key={b.id} className="list-item" style={{ width: '100%', background: 'none', border: 0, borderBottom: '1px solid var(--line)', textAlign: 'left', cursor: 'pointer', color: 'inherit' }} onClick={() => setBookingModal({ booking: b })}>
        <span className="o-icon-chip"><Icon size={15} /></span>
        <div className="grow">
          <div className="ellipsis small" style={{ fontWeight: 500 }}>{b.title}</div>
          <div className="tiny muted num">{fmtDate(b.date, { weekday: 'short', day: 'numeric', month: 'short' })} · {b.start}–{b.end} · {b.kind}</div>
        </div>
        <MemberAvatar id={b.memberId} />
      </button>
    );
  }
}

function ExpenseModal({ projectId, onClose }: { projectId: string; onClose: () => void }) {
  const { db, create } = useStore();
  const toast = useToast();
  const [f, setF] = useState({ date: today(), category: 'Materials' as ExpenseCategory, vendor: '', amount: '', note: '' });
  const [errors, setErrors] = useState<Record<string, string>>({});
  const save = () => {
    const e: Record<string, string> = {};
    const amount = Number(f.amount);
    if (!f.vendor.trim()) e.vendor = 'Who was it paid to?';
    if (!f.amount || !Number.isFinite(amount) || amount <= 0) e.amount = 'Enter an amount above zero.';
    if (!f.date) e.date = 'Pick a date.';
    setErrors(e);
    if (Object.keys(e).length) return;
    const row: Omit<Expense, 'id'> = { projectId, date: f.date, category: f.category, vendor: f.vendor.trim(), amount: Math.round(amount * 100) / 100, note: f.note.trim() || undefined };
    create('expenses', row);
    toast(`Expense added · ${fmtMoney(row.amount, db.settings.currency)}`);
    onClose();
  };
  return (
    <Modal title="Add expense" onClose={onClose} footer={<><button className="btn" onClick={onClose}>Cancel</button><button className="btn primary" onClick={save}>Add expense</button></>}>
      <form className="form-grid" onSubmit={(e) => { e.preventDefault(); save(); }}>
        <div>
          <TextField label="Vendor *" name="vendor" autoFocus value={f.vendor} onChange={(e) => setF({ ...f, vendor: e.target.value })} placeholder="e.g. Harbor Lumber" />
          {errors.vendor && <div className="o-field-error">{errors.vendor}</div>}
        </div>
        <div>
          <TextField label={`Amount (${db.settings.currency}) *`} name="amount" type="number" min={0} step="0.01" value={f.amount} onChange={(e) => setF({ ...f, amount: e.target.value })} />
          {errors.amount && <div className="o-field-error">{errors.amount}</div>}
        </div>
        <SelectField label="Category" name="category" value={f.category} onChange={(e) => setF({ ...f, category: e.target.value as ExpenseCategory })}>
          {EXPENSE_CATEGORIES.map((c) => <option key={c}>{c}</option>)}
        </SelectField>
        <div>
          <TextField label="Date *" type="date" name="date" value={f.date} onChange={(e) => setF({ ...f, date: e.target.value })} />
          {errors.date && <div className="o-field-error">{errors.date}</div>}
        </div>
        <TextField className="full" label="Note" name="note" value={f.note} onChange={(e) => setF({ ...f, note: e.target.value })} />
        <button type="submit" hidden />
      </form>
    </Modal>
  );
}

function TimeModal({ projectId, onClose }: { projectId: string; onClose: () => void }) {
  const { db, create } = useStore();
  const toast = useToast();
  const [f, setF] = useState({ date: today(), memberId: db.team.find((m) => m.active)?.id ?? '', hours: '8', note: '' });
  const [errors, setErrors] = useState<Record<string, string>>({});
  const save = () => {
    const e: Record<string, string> = {};
    const hours = Number(f.hours);
    if (!f.memberId) e.memberId = 'Pick a team member.';
    if (!Number.isFinite(hours) || hours <= 0 || hours > 24) e.hours = 'Between 0 and 24 hours.';
    if (!f.date) e.date = 'Pick a date.';
    setErrors(e);
    if (Object.keys(e).length) return;
    const row: Omit<TimeEntry, 'id'> = { projectId, memberId: f.memberId, date: f.date, hours: Math.round(hours * 4) / 4, note: f.note.trim() || undefined };
    create('timeEntries', row);
    toast(`Logged ${row.hours}h`);
    onClose();
  };
  return (
    <Modal title="Log hours" onClose={onClose} footer={<><button className="btn" onClick={onClose}>Cancel</button><button className="btn primary" onClick={save} disabled={!db.team.length}>Log hours</button></>}>
      <form className="form-grid" onSubmit={(e) => { e.preventDefault(); save(); }}>
        <div>
          <SelectField label="Team member *" name="memberId" value={f.memberId} onChange={(e) => setF({ ...f, memberId: e.target.value })}>
            {!db.team.length && <option value="">No team members</option>}
            {db.team.map((m) => <option key={m.id} value={m.id}>{m.name} · {m.dayRate ? `${fmtMoney(m.dayRate, db.settings.currency)}/day` : `${fmtMoney(m.hourlyRate, db.settings.currency)}/h`}</option>)}
          </SelectField>
          {errors.memberId && <div className="o-field-error">{errors.memberId}</div>}
        </div>
        <div>
          <TextField label="Hours *" name="hours" type="number" min={0} max={24} step="0.25" value={f.hours} onChange={(e) => setF({ ...f, hours: e.target.value })} />
          {errors.hours && <div className="o-field-error">{errors.hours}</div>}
        </div>
        <TextField label="Date *" type="date" name="date" value={f.date} onChange={(e) => setF({ ...f, date: e.target.value })} />
        <TextField label="Note" name="note" value={f.note} onChange={(e) => setF({ ...f, note: e.target.value })} />
        <button type="submit" hidden />
      </form>
    </Modal>
  );
}
