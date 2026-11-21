import { useState } from 'react';
import { Trash2 } from 'lucide-react';
import { useStore } from '../../data/store';
import type { Booking, ID } from '../../data/types';
import { ConfirmDialog, Modal, SelectField, TextField, useToast } from '../../components/ui';
import { fmtDate, timeToMinutes, today } from '../../lib/format';
import { BOOKING_KINDS, sortBookings } from './helpers';

// Create / edit a planner booking. `initial` pre-fills a new booking; `booking` edits one.
export default function BookingModal({ booking, initial, onClose }: { booking?: Booking; initial?: Partial<Booking>; onClose: () => void }) {
  const { db, create, update, remove } = useStore();
  const toast = useToast();
  const activeProjects = db.projects.filter((p) => p.stage !== 'Complete' || p.id === (booking?.projectId ?? initial?.projectId));
  const members = db.team.filter((m) => m.active || m.id === booking?.memberId);
  const [f, setF] = useState<Omit<Booking, 'id'>>(() => ({
    title: booking?.title ?? initial?.title ?? '',
    projectId: booking?.projectId ?? initial?.projectId ?? activeProjects[0]?.id ?? '',
    memberId: booking?.memberId ?? initial?.memberId ?? members[0]?.id ?? '',
    date: booking?.date ?? initial?.date ?? today(),
    start: booking?.start ?? initial?.start ?? '09:00',
    end: booking?.end ?? initial?.end ?? '11:00',
    kind: booking?.kind ?? initial?.kind ?? 'Site work',
    dependsOn: booking?.dependsOn ?? initial?.dependsOn,
  }));
  const [errors, setErrors] = useState<Record<string, string>>({});
  const [confirm, setConfirm] = useState(false);
  const set = <K extends keyof typeof f>(k: K, v: (typeof f)[K]) => setF((x) => ({ ...x, [k]: v }));

  // Possible predecessors: same-day bookings, never itself or something that depends on it.
  const dependants = new Set<ID>();
  if (booking) {
    const walk = (id: ID) => {
      for (const b of db.bookings) {
        if (b.dependsOn === id && !dependants.has(b.id)) {
          dependants.add(b.id);
          walk(b.id);
        }
      }
    };
    walk(booking.id);
  }
  const candidates = sortBookings(db.bookings.filter((b) => b.date === f.date && b.id !== booking?.id && !dependants.has(b.id)));
  const memberName = (id: ID) => db.team.find((m) => m.id === id)?.name.split(' ')[0] ?? '?';

  const save = () => {
    const e: Record<string, string> = {};
    if (!f.title.trim()) e.title = 'Give the booking a title.';
    if (!f.projectId) e.projectId = 'Pick a project.';
    if (!f.memberId) e.memberId = 'Pick a team member.';
    if (!f.date) e.date = 'Pick a date.';
    if (!f.start || !f.end || timeToMinutes(f.end) <= timeToMinutes(f.start)) e.end = 'End must be after start.';
    setErrors(e);
    if (Object.keys(e).length) return;
    const dependsOn = f.dependsOn && candidates.some((c) => c.id === f.dependsOn) ? f.dependsOn : undefined;
    const row = { ...f, title: f.title.trim(), dependsOn };
    if (booking) {
      update('bookings', booking.id, row);
      toast('Booking updated');
    } else {
      create('bookings', row);
      toast(`Booked ${memberName(f.memberId)} · ${fmtDate(f.date)}`);
    }
    onClose();
  };

  if (confirm && booking) {
    return (
      <ConfirmDialog
        title="Delete booking?"
        message={`“${booking.title}” on ${fmtDate(booking.date)} will be removed from the planner.`}
        onCancel={() => setConfirm(false)}
        onConfirm={() => {
          remove('bookings', booking.id);
          toast('Booking deleted');
          onClose();
        }}
      />
    );
  }

  const noData = !db.projects.length || !db.team.length;

  return (
    <Modal
      title={booking ? 'Edit booking' : 'New booking'}
      onClose={onClose}
      footer={
        <>
          {booking && (
            <button className="btn ghost danger" style={{ marginRight: 'auto' }} onClick={() => setConfirm(true)}>
              <Trash2 size={14} /> Delete
            </button>
          )}
          <button className="btn" onClick={onClose}>Cancel</button>
          <button className="btn primary" onClick={save} disabled={noData}>{booking ? 'Save' : 'Book it'}</button>
        </>
      }
    >
      {noData ? (
        <p className="muted">Add at least one project and one team member before booking crew time.</p>
      ) : (
        <form className="form-grid" onSubmit={(e) => { e.preventDefault(); save(); }}>
          <div className="full">
            <TextField label="Title *" value={f.title} autoFocus onChange={(e) => set('title', e.target.value)} placeholder="e.g. Cabinet install" name="title" />
            {errors.title && <div className="o-field-error">{errors.title}</div>}
          </div>
          <div>
            <SelectField label="Project *" value={f.projectId} onChange={(e) => set('projectId', e.target.value)} name="projectId">
              {activeProjects.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
            </SelectField>
            {errors.projectId && <div className="o-field-error">{errors.projectId}</div>}
          </div>
          <div>
            <SelectField label="Team member *" value={f.memberId} onChange={(e) => set('memberId', e.target.value)} name="memberId">
              {members.map((m) => <option key={m.id} value={m.id}>{m.name} · {m.trade}</option>)}
            </SelectField>
            {errors.memberId && <div className="o-field-error">{errors.memberId}</div>}
          </div>
          <TextField label="Date *" type="date" value={f.date} onChange={(e) => set('date', e.target.value)} name="date" />
          <SelectField label="Kind" value={f.kind} onChange={(e) => set('kind', e.target.value as Booking['kind'])} name="kind">
            {BOOKING_KINDS.map((k) => <option key={k}>{k}</option>)}
          </SelectField>
          <TextField label="Start *" type="time" step={900} value={f.start} onChange={(e) => set('start', e.target.value)} name="start" />
          <div>
            <TextField label="End *" type="time" step={900} value={f.end} onChange={(e) => set('end', e.target.value)} name="end" />
            {errors.end && <div className="o-field-error">{errors.end}</div>}
          </div>
          <SelectField className="full" label="Depends on (draws a connector)" value={f.dependsOn ?? ''} onChange={(e) => set('dependsOn', e.target.value || undefined)} name="dependsOn">
            <option value="">Nothing</option>
            {candidates.map((c) => <option key={c.id} value={c.id}>{c.start}–{c.end} · {c.title} · {memberName(c.memberId)}</option>)}
          </SelectField>
          <button type="submit" hidden />
        </form>
      )}
    </Modal>
  );
}
