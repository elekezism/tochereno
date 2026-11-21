import { useState } from 'react';
import { Link, useNavigate, useParams } from 'react-router-dom';
import { FileText, Mail, MapPin, Pencil, Phone, Plus, Receipt, StickyNote, Trash2, Building2 } from 'lucide-react';
import { useStore } from '../data/store';
import { Avatar, Badge, Card, ConfirmDialog, EmptyState, Progress, stageTone, useToast } from '../components/ui';
import { fmtDate, fmtMoney, initialsOf } from '../lib/format';
import { BackLink, Kpi, NotFound } from './biz/shared';
import { ClientModal } from './biz/ClientForm';
import { invoiceStatus, invoiceTotal, isOpenInvoice } from './biz/util';
import { NewEstimateModal } from './Estimates';
import { NewInvoiceModal } from './Invoices';

export default function ClientDetail() {
  const { id } = useParams();
  const { db, remove } = useStore();
  const navigate = useNavigate();
  const toast = useToast();
  const [editing, setEditing] = useState(false);
  const [deleting, setDeleting] = useState(false);
  const [newEst, setNewEst] = useState(false);
  const [newInv, setNewInv] = useState(false);
  const c = db.clients.find((x) => x.id === id);
  if (!c) return <NotFound what="Client" to="/clients" label="Back to clients" />;

  const cur = db.settings.currency;
  const money = (n: number) => fmtMoney(n, cur);
  const projects = db.projects.filter((p) => p.clientId === c.id);
  const estimates = db.estimates.filter((e) => e.clientId === c.id).sort((a, b) => b.createdAt.localeCompare(a.createdAt));
  const invoices = db.invoices.filter((i) => i.clientId === c.id).sort((a, b) => b.issueDate.localeCompare(a.issueDate));
  const paid = invoices.filter((i) => i.status === 'Paid').reduce((s, i) => s + invoiceTotal(i), 0);
  const owed = invoices.filter(isOpenInvoice).reduce((s, i) => s + invoiceTotal(i), 0);
  const overdue = invoices.filter((i) => invoiceStatus(i) === 'Overdue').reduce((s, i) => s + invoiceTotal(i), 0);
  const contract = projects.reduce((s, p) => s + p.contractValue, 0);
  const pid = new Set(projects.map((p) => p.id));
  const cascadeCounts = {
    bookings: db.bookings.filter((b) => pid.has(b.projectId)).length,
    tasks: db.tasks.filter((t) => pid.has(t.projectId)).length,
    expenses: db.expenses.filter((e) => pid.has(e.projectId)).length,
    time: db.timeEntries.filter((e) => pid.has(e.projectId)).length,
  };
  const plural = (n: number, w: string) => `${n} ${w}${n === 1 ? '' : 's'}`;

  return (
    <div>
      <BackLink to="/clients" label="Clients" />
      <div className="page-head fade-in">
        <div className="row" style={{ gap: 12 }}>
          <Avatar large initials={initialsOf(c.company || c.name) || '?'} />
          <div>
            <h1>{c.name}</h1>
            <p className="muted">{c.company ? `${c.company} · ` : ''}Client since {fmtDate(c.createdAt, { month: 'long', year: 'numeric' })}</p>
          </div>
        </div>
        <div className="page-actions">
          <button className="btn" onClick={() => setEditing(true)}><Pencil size={14} /> Edit</button>
          <button className="btn" onClick={() => setNewEst(true)}><FileText size={14} /> New estimate</button>
          <button className="btn primary" onClick={() => setNewInv(true)} disabled={!projects.length} title={projects.length ? undefined : 'Client has no projects yet'}><Receipt size={14} /> New invoice</button>
          <button className="btn danger" onClick={() => setDeleting(true)}><Trash2 size={14} /> Delete</button>
        </div>
      </div>

      <div className="kpis">
        <Kpi dark label="Balance owed" value={owed} format={money} foot={overdue ? `${money(overdue)} overdue` : 'Nothing overdue'} />
        <Kpi label="Lifetime value" value={paid} format={money} foot="Paid invoices" />
        <Kpi label="Contract value" value={contract} format={money} foot={plural(projects.length, 'project')} />
        <Kpi label="Estimates" value={estimates.length} format={(n) => String(Math.round(n))} foot={`${estimates.filter((e) => e.status === 'Accepted').length} accepted`} />
      </div>

      <div className="doc-layout">
        <div className="doc-main">
          <Card title="Projects" subtitle={plural(projects.length, 'project')}>
            {projects.length === 0 ? (
              <EmptyState title="No projects yet" hint="Accept an estimate and convert it, or add one on the Projects page." />
            ) : (
              <div className="list mini-list">
                {projects.map((p) => (
                  <Link key={p.id} to={`/projects/${p.id}`} className="list-item">
                    <div className="grow">
                      <b className="ellipsis" style={{ display: 'block' }}>{p.name}</b>
                      <span className="sub">{p.type} · {fmtDate(p.startDate)} – {fmtDate(p.endDate)}</span>
                    </div>
                    <div style={{ width: 90 }} className="hide-sm"><Progress value={p.progress} /></div>
                    <span className="num small" style={{ width: 70, textAlign: 'right' }}>{fmtMoney(p.contractValue, cur, true)}</span>
                    <Badge tone={stageTone(p.stage)}>{p.stage}</Badge>
                  </Link>
                ))}
              </div>
            )}
          </Card>
          <Card title="Invoices" subtitle={`${money(paid)} paid · ${money(owed)} owed`} action={<button className="btn sm" onClick={() => setNewInv(true)} disabled={!projects.length}><Plus size={13} /> Invoice</button>}>
            {invoices.length === 0 ? (
              <EmptyState title="No invoices yet" />
            ) : (
              <div className="list mini-list">
                {invoices.map((i) => {
                  const s = invoiceStatus(i);
                  return (
                    <Link key={i.id} to={`/invoices/${i.id}`} className="list-item">
                      <span className="num small muted" style={{ width: 74 }}>{i.number}</span>
                      <div className="grow">
                        <span className="ellipsis" style={{ display: 'block' }}>{i.lineItems[0]?.description || db.projects.find((p) => p.id === i.projectId)?.name || '—'}</span>
                        <span className="sub">Issued {fmtDate(i.issueDate)} · due {fmtDate(i.dueDate)}</span>
                      </div>
                      <b className="num nowrap">{money(invoiceTotal(i))}</b>
                      <Badge tone={stageTone(s)}>{s}</Badge>
                    </Link>
                  );
                })}
              </div>
            )}
          </Card>
          <Card title="Estimates" action={<button className="btn sm" onClick={() => setNewEst(true)}><Plus size={13} /> Estimate</button>}>
            {estimates.length === 0 ? (
              <EmptyState title="No estimates yet" />
            ) : (
              <div className="list mini-list">
                {estimates.map((e) => (
                  <Link key={e.id} to={`/estimates/${e.id}`} className="list-item">
                    <span className="num small muted" style={{ width: 74 }}>{e.number}</span>
                    <div className="grow">
                      <span className="ellipsis" style={{ display: 'block' }}>{e.title || 'Untitled'}</span>
                      <span className="sub">Created {fmtDate(e.createdAt)}</span>
                    </div>
                    <b className="num nowrap">{money(invoiceTotal(e))}</b>
                    <Badge tone={stageTone(e.status)}>{e.status}</Badge>
                  </Link>
                ))}
              </div>
            )}
          </Card>
        </div>
        <div className="doc-side">
          <Card title="Contact" action={<button className="btn ghost icon" aria-label="Edit contact" onClick={() => setEditing(true)}><Pencil size={14} /></button>}>
            <div className="contact-lines">
              {c.company && <div><Building2 size={14} /><span>{c.company}</span></div>}
              <div><Mail size={14} />{c.email ? <a href={`mailto:${c.email}`}>{c.email}</a> : <span className="muted">No email</span>}</div>
              <div><Phone size={14} />{c.phone ? <a href={`tel:${c.phone.replace(/[^\d+]/g, '')}`}>{c.phone}</a> : <span className="muted">No phone</span>}</div>
              <div><MapPin size={14} /><span>{c.address || <span className="muted">No address</span>}</span></div>
              {c.notes && <div><StickyNote size={14} /><span className="muted">{c.notes}</span></div>}
            </div>
          </Card>
        </div>
      </div>

      {editing && <ClientModal initial={c} onClose={() => setEditing(false)} />}
      {newEst && <NewEstimateModal presetClientId={c.id} onClose={() => setNewEst(false)} onCreated={(eid) => navigate(`/estimates/${eid}`)} />}
      {newInv && <NewInvoiceModal presetClientId={c.id} onClose={() => setNewInv(false)} onCreated={(iid) => navigate(`/invoices/${iid}`)} />}
      {deleting && (
        <ConfirmDialog
          title={`Delete ${c.name}?`}
          confirmLabel="Delete client and records"
          message={
            projects.length + estimates.length + invoices.length === 0
              ? 'This client has no projects, estimates or invoices. The contact is removed permanently.'
              : `This also permanently deletes ${plural(projects.length, 'project')}, ${plural(estimates.length, 'estimate')} and ${plural(invoices.length, 'invoice')} — plus everything on those projects (${plural(cascadeCounts.bookings, 'booking')}, ${plural(cascadeCounts.tasks, 'task')}, ${plural(cascadeCounts.expenses, 'expense')}, ${plural(cascadeCounts.time, 'time entry').replace('entrys', 'entries')}). This cannot be undone.`
          }
          onCancel={() => setDeleting(false)}
          onConfirm={() => {
            remove('clients', c.id);
            toast(`${c.name} deleted`);
            navigate('/clients');
          }}
        />
      )}
    </div>
  );
}
