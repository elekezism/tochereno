import { useState } from 'react';
import { Banknote, Mail, Pencil, Phone, Plus, Power, Trash2, Users } from 'lucide-react';
import { useStore } from '../data/store';
import { TRADES, type TeamMember, type Trade, type WorkerPaymentKind } from '../data/types';
import { Avatar, Badge, Card, ConfirmDialog, EmptyState, Modal, PageHeader, Progress, SelectField, TextField, useToast } from '../components/ui';
import { addDays, fmtDate, fmtMoney, fmtNumber, hoursBetween, initialsOf, startOfWeek, today } from '../lib/format';
import { FilterPills, Kpi, NumInput } from './biz/shared';
import { costPerHour, workerBalance } from './biz/util';

type Show = 'active' | 'all';

export default function Team() {
  const { db, update, remove } = useStore();
  const toast = useToast();
  const cur = db.settings.currency;
  const [show, setShow] = useState<Show>('active');
  const [editing, setEditing] = useState<TeamMember | 'new' | null>(null);
  const [deleting, setDeleting] = useState<TeamMember | null>(null);
  const [paying, setPaying] = useState<TeamMember | null>(null);
  const ws = startOfWeek(today());
  const we = addDays(ws, 6);

  const booked = (id: string) => db.bookings.filter((b) => b.memberId === id && b.date >= ws && b.date <= we).reduce((s, b) => s + hoursBetween(b.start, b.end), 0);
  const logged = (id: string) => db.timeEntries.filter((e) => e.memberId === id && e.date >= ws && e.date <= we).reduce((s, e) => s + e.hours, 0);
  const members = db.team.filter((m) => show === 'all' || m.active).sort((a, b) => Number(b.active) - Number(a.active) || a.name.localeCompare(b.name));
  const active = db.team.filter((m) => m.active);
  const cap = active.reduce((s, m) => s + m.weeklyCapacityHours, 0);
  const bookedAll = active.reduce((s, m) => s + booked(m.id), 0);
  const avgRate = active.length ? active.reduce((s, m) => s + costPerHour(m), 0) / active.length : 0;
  const owedAll = active.reduce((s, m) => s + Math.max(0, workerBalance(db, m.id).owed), 0);

  return (
    <div>
      <PageHeader title="Team" subtitle={`${active.length} active crew · week of ${fmtDate(ws)}`} actions={<button className="btn primary" onClick={() => setEditing('new')}><Plus size={15} /> Add member</button>} />
      <div className="kpis">
        <Kpi dark label="Booked this week" value={bookedAll} format={(n) => `${fmtNumber(n, 0)} h`} foot={`of ${fmtNumber(cap, 0)} h capacity`} />
        <Kpi label="Utilisation" value={cap ? (bookedAll / cap) * 100 : 0} format={(n) => `${Math.round(n)}%`} foot="Planner bookings vs capacity" />
        <Kpi label="Open capacity" value={Math.max(0, cap - bookedAll)} format={(n) => `${fmtNumber(n, 0)} h`} foot="Still free this week" />
        <Kpi label="Crew pay owed" value={owedAll} format={(n) => fmtMoney(n, cur)} foot={`Time logged minus pay recorded · avg ${fmtMoney(avgRate, cur)}/h`} />
      </div>
      <div className="toolbar fade-in">
        <FilterPills<Show> value={show} onChange={setShow} options={[{ value: 'active', label: 'Active', count: active.length }, { value: 'all', label: 'Everyone', count: db.team.length }]} />
      </div>
      {members.length === 0 ? (
        <Card><EmptyState icon={<Users size={28} />} title="No crew yet" hint="Add the people who work on your jobs." action={<button className="btn primary" onClick={() => setEditing('new')}><Plus size={14} /> Add member</button>} /></Card>
      ) : (
        <div className="member-grid">
          {members.map((m, i) => {
            const b = booked(m.id);
            const pctBooked = m.weeklyCapacityHours ? (b / m.weeklyCapacityHours) * 100 : 0;
            const bal = workerBalance(db, m.id);
            return (
              <section key={m.id} className={`card member-card fade-in ${m.active ? '' : 'inactive'}`} style={{ animationDelay: `${Math.min(i, 10) * 30}ms` }}>
                <div className="row" style={{ gap: 12 }}>
                  <Avatar large initials={m.initials} title={m.name} />
                  <div className="grow">
                    <b className="ellipsis" style={{ display: 'block', fontSize: 15 }}>{m.name}</b>
                    <span className="sub ellipsis">{m.role || '—'}</span>
                  </div>
                  {m.active ? <Badge>{m.trade}</Badge> : <Badge tone="warn">Inactive</Badge>}
                </div>
                <div className="member-stats">
                  {m.dayRate ? <div><b>{fmtMoney(m.dayRate, cur)}</b><span>per day</span></div> : <div><b>{fmtMoney(m.hourlyRate, cur)}</b><span>per hour</span></div>}
                  <div><b>{fmtNumber(logged(m.id), 1)} h</b><span>logged this week</span></div>
                  <div><b style={bal.owed > 0 ? { color: 'var(--warn)' } : undefined}>{fmtMoney(bal.owed, cur)}</b><span>{bal.owed < 0 ? 'advanced' : 'owed'}</span></div>
                </div>
                <div className="sub small">
                  {fmtNumber(bal.days, 1)} days worked · earned {fmtMoney(bal.earned, cur)} · paid {fmtMoney(bal.paid, cur)}
                </div>
                <div>
                  <div className="spread small" style={{ marginBottom: 6 }}>
                    <span className="muted">Booked this week</span>
                    <span className="num"><b>{fmtNumber(b, 1)}</b> / {m.weeklyCapacityHours} h</span>
                  </div>
                  <Progress value={pctBooked} accent={pctBooked > 100} />
                  {pctBooked > 100 && <span className="sub" style={{ color: 'var(--warn)', marginTop: 4 }}>Over capacity by {fmtNumber(b - m.weeklyCapacityHours, 1)} h</span>}
                </div>
                <div className="contact-lines small">
                  {m.phone && <div><Phone size={13} /><a href={`tel:${m.phone.replace(/[^\d+]/g, '')}`}>{m.phone}</a></div>}
                  {m.email && <div><Mail size={13} /><a href={`mailto:${m.email}`} className="ellipsis">{m.email}</a></div>}
                </div>
                <div className="row" style={{ marginTop: 'auto' }}>
                  <button className="btn sm" onClick={() => setEditing(m)}><Pencil size={13} /> Edit</button>
                  <button className="btn sm" onClick={() => setPaying(m)}><Banknote size={13} /> Record pay</button>
                  <button className="btn sm" onClick={() => { update('team', m.id, { active: !m.active }); toast(m.active ? `${m.name} deactivated` : `${m.name} reactivated`); }}>
                    <Power size={13} /> {m.active ? 'Deactivate' : 'Activate'}
                  </button>
                  <button className="btn sm ghost danger" style={{ marginLeft: 'auto' }} aria-label={`Delete ${m.name}`} onClick={() => setDeleting(m)}><Trash2 size={13} /></button>
                </div>
              </section>
            );
          })}
        </div>
      )}
      {editing && <MemberModal initial={editing === 'new' ? undefined : editing} onClose={() => setEditing(null)} />}
      {paying && <PayModal member={paying} onClose={() => setPaying(null)} />}
      {deleting && (() => {
        const nb = db.bookings.filter((b) => b.memberId === deleting.id).length;
        const nt = db.timeEntries.filter((e) => e.memberId === deleting.id).length;
        return (
          <ConfirmDialog
            title={`Delete ${deleting.name}?`}
            message={`This permanently removes ${deleting.name}, ${nb} planner booking${nb === 1 ? '' : 's'}, ${nt} time entr${nt === 1 ? 'y' : 'ies'} (which also drops their hours and labour cost from Reports) and their pay records. Tasks assigned to them become unassigned. To keep history, deactivate instead.`}
            onCancel={() => setDeleting(null)}
            onConfirm={() => { remove('team', deleting.id); toast(`${deleting.name} deleted`); setDeleting(null); }}
          />
        );
      })()}
    </div>
  );
}

function MemberModal({ initial, onClose }: { initial?: TeamMember; onClose: () => void }) {
  const { create, update } = useStore();
  const toast = useToast();
  const [f, setF] = useState({
    name: initial?.name ?? '',
    role: initial?.role ?? '',
    trade: initial?.trade ?? ('General' as Trade),
    phone: initial?.phone ?? '',
    email: initial?.email ?? '',
    hourlyRate: initial?.hourlyRate ?? 45,
    dayRate: initial?.dayRate ?? 200,
    perDay: !!initial?.dayRate,
    weeklyCapacityHours: initial?.weeklyCapacityHours ?? 40,
  });
  const [tried, setTried] = useState(false);
  const errors = {
    name: !f.name.trim(),
    rate: f.perDay ? !(f.dayRate > 0) : !(f.hourlyRate >= 0),
    cap: !(f.weeklyCapacityHours > 0 && f.weeklyCapacityHours <= 100),
    email: !!f.email.trim() && !/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(f.email.trim()),
  };
  const bad = Object.values(errors).some(Boolean);
  const initials = initialsOf(f.name) || '?';

  const submit = (e: React.FormEvent) => {
    e.preventDefault();
    setTried(true);
    if (bad) return;
    const { perDay, dayRate, ...rest } = f;
    const row = {
      ...rest, name: f.name.trim(), role: f.role.trim(), phone: f.phone.trim(), email: f.email.trim(), initials,
      // Keep hourlyRate meaningful for day-rate crew too (a full day is 8 h).
      dayRate: perDay ? dayRate : undefined, hourlyRate: perDay ? Math.round((dayRate / 8) * 100) / 100 : f.hourlyRate,
    };
    if (initial) update('team', initial.id, row);
    else create('team', { ...row, active: true });
    toast(initial ? `${row.name} updated` : `${row.name} added to the crew`);
    onClose();
  };

  return (
    <Modal title={initial ? 'Edit team member' : 'Add team member'} onClose={onClose} footer={<><button className="btn" onClick={onClose}>Cancel</button><button className="btn primary" type="submit" form="member-form">{initial ? 'Save' : 'Add member'}</button></>}>
      <form id="member-form" className="form-grid" onSubmit={submit} noValidate>
        <div className="full row" style={{ gap: 12 }}>
          <Avatar large initials={initials} />
          <TextField label="Full name *" className="grow" value={f.name} autoFocus onChange={(e) => setF({ ...f, name: e.target.value })} />
        </div>
        {tried && errors.name && <div className="error-text full">Enter a name.</div>}
        <TextField label="Role" value={f.role} placeholder="e.g. Carpenter" onChange={(e) => setF({ ...f, role: e.target.value })} />
        <SelectField label="Trade" value={f.trade} onChange={(e) => setF({ ...f, trade: e.target.value as Trade })}>
          {TRADES.map((t) => <option key={t}>{t}</option>)}
        </SelectField>
        <SelectField label="Paid" value={f.perDay ? 'day' : 'hour'} onChange={(e) => setF({ ...f, perDay: e.target.value === 'day' })}>
          <option value="hour">Per hour</option>
          <option value="day">Per day (half day = half)</option>
        </SelectField>
        {f.perDay
          ? <label className="field"><span>Day rate *</span><NumInput value={f.dayRate} min={0} step="5" onValue={(n) => setF({ ...f, dayRate: n })} aria-label="Day rate" /></label>
          : <label className="field"><span>Cost rate per hour</span><NumInput value={f.hourlyRate} min={0} step="0.5" onValue={(n) => setF({ ...f, hourlyRate: n })} aria-label="Hourly rate" /></label>}
        {tried && errors.rate && <div className="error-text full">Enter a rate above zero.</div>}
        <label className="field"><span>Weekly capacity (hours) *</span><NumInput value={f.weeklyCapacityHours} min={1} max={100} onValue={(n) => setF({ ...f, weeklyCapacityHours: n })} aria-label="Weekly capacity" /></label>
        {tried && errors.cap && <div className="error-text full">Capacity must be between 1 and 100 hours.</div>}
        <TextField label="Phone" type="tel" value={f.phone} onChange={(e) => setF({ ...f, phone: e.target.value })} />
        <TextField label="Email" type="email" value={f.email} onChange={(e) => setF({ ...f, email: e.target.value })} />
        {tried && errors.email && <div className="error-text full">That email address doesn’t look right.</div>}
      </form>
    </Modal>
  );
}

function PayModal({ member, onClose }: { member: TeamMember; onClose: () => void }) {
  const { db, create, remove } = useStore();
  const toast = useToast();
  const cur = db.settings.currency;
  const bal = workerBalance(db, member.id);
  const [f, setF] = useState({ amount: Math.max(0, bal.owed), date: today(), kind: 'Wage' as WorkerPaymentKind, note: '' });
  const [tried, setTried] = useState(false);
  const history = db.workerPayments.filter((p) => p.memberId === member.id).sort((a, b) => (a.date < b.date ? 1 : -1)).slice(0, 8);

  const submit = (e: React.FormEvent) => {
    e.preventDefault();
    setTried(true);
    if (!(f.amount > 0) || !f.date) return;
    create('workerPayments', { memberId: member.id, date: f.date, amount: f.amount, kind: f.kind, note: f.note.trim() || undefined });
    toast(`${f.kind === 'Advance' ? 'Advance' : 'Pay'} of ${fmtMoney(f.amount, cur)} recorded for ${member.name}`);
    onClose();
  };

  return (
    <Modal title={`Pay ${member.name}`} onClose={onClose} footer={<><button className="btn" onClick={onClose}>Cancel</button><button className="btn primary" type="submit" form="pay-form">Record</button></>}>
      <form id="pay-form" className="form-grid" onSubmit={submit} noValidate>
        <p className="hint full">
          {fmtNumber(bal.days, 1)} days worked{member.dayRate ? ` at ${fmtMoney(member.dayRate, cur)}/day` : ''} · earned {fmtMoney(bal.earned, cur)} · paid {fmtMoney(bal.paid, cur)} · <b>{bal.owed >= 0 ? `owed ${fmtMoney(bal.owed, cur)}` : `advanced ${fmtMoney(-bal.owed, cur)}`}</b>
        </p>
        <label className="field"><span>Amount *</span><NumInput value={f.amount} min={0} step="any" onValue={(n) => setF({ ...f, amount: n })} aria-label="Amount" /></label>
        <TextField label="Date *" type="date" value={f.date} onChange={(e) => setF({ ...f, date: e.target.value })} />
        <SelectField label="Type" value={f.kind} onChange={(e) => setF({ ...f, kind: e.target.value as WorkerPaymentKind })}>
          <option value="Wage">Wages for days worked</option>
          <option value="Advance">Advance (ứng trước)</option>
        </SelectField>
        <TextField label="Note" value={f.note} placeholder="e.g. 7 days, Jul 15–23" onChange={(e) => setF({ ...f, note: e.target.value })} />
        {tried && !(f.amount > 0) && <div className="error-text full">Enter an amount above zero.</div>}
        {history.length > 0 && (
          <div className="full">
            <span className="sub">Recent pay</span>
            <table className="table small"><tbody>
              {history.map((p) => (
                <tr key={p.id}>
                  <td>{fmtDate(p.date)}</td>
                  <td>{p.kind}{p.days ? ` · ${p.days} days` : ''}{p.note ? ` · ${p.note}` : ''}</td>
                  <td className="right num">{fmtMoney(p.amount, cur)}</td>
                  <td className="right"><button type="button" className="btn sm ghost danger" aria-label="Delete payment" onClick={() => { remove('workerPayments', p.id); toast('Payment deleted'); }}><Trash2 size={12} /></button></td>
                </tr>
              ))}
            </tbody></table>
          </div>
        )}
      </form>
    </Modal>
  );
}
