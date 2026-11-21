import { useEffect, useMemo, useState } from 'react';
import { useSearchParams } from 'react-router-dom';
import { ChevronLeft, ChevronRight, Plus, CalendarDays, Clock3, ClipboardCheck, MessagesSquare } from 'lucide-react';
import { useLookup, useStore } from '../data/store';
import type { Booking, ID, TeamMember, Trade } from '../data/types';
import { Avatar, Card, Segmented, useToast } from '../components/ui';
import { HBar } from '../components/charts';
import { addDays, fmtDate, minutesToTime, parseISODate, timeToMinutes, today } from '../lib/format';
import DayTimeline from './ops/DayTimeline';
import BookingModal from './ops/BookingModal';
import { KIND_ICON, bookedHours, fmtHours, sortBookings, weekDates } from './ops/helpers';
import { useColumnDrag } from './ops/useColumnDrag';
import '../styles/ops.css';

type View = 'day' | 'week';
type ModalState = { booking?: Booking; initial?: Partial<Booking> } | null;
const VIEW_KEY = 'toche-ops.planner.view';

function loadView(): View {
  try {
    return localStorage.getItem(VIEW_KEY) === 'week' ? 'week' : 'day';
  } catch {
    return 'day';
  }
}

export default function Planner() {
  const { db, update } = useStore();
  const project = useLookup('projects');
  const toast = useToast();
  const [params, setParams] = useSearchParams();
  const [date, setDate] = useState(() => params.get('date') || today());
  const [view, setViewState] = useState<View>(loadView);
  const [trade, setTrade] = useState<Trade | 'Everyone'>('Everyone');
  const [modal, setModal] = useState<ModalState>(null);

  const setView = (v: View) => {
    setViewState(v);
    try { localStorage.setItem(VIEW_KEY, v); } catch { /* ignore */ }
  };

  // Deep links: ?new=1&date=YYYY-MM-DD (top-bar "New booking"), ?open=<bookingId>, ?date=…
  useEffect(() => {
    const d = params.get('date');
    const isNew = params.get('new') === '1';
    const open = params.get('open');
    if (!d && !isNew && !open) return;
    const valid = d && /^\d{4}-\d{2}-\d{2}$/.test(d) ? d : null;
    if (valid) setDate(valid);
    if (isNew) setModal({ initial: { date: valid ?? today() } });
    if (open) {
      const b = db.bookings.find((x) => x.id === open);
      if (b) {
        setDate(b.date);
        setView('day');
        setModal({ booking: b });
      }
    }
    setParams({}, { replace: true });
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [params]);

  const trades = useMemo(() => {
    const present = new Set(db.team.filter((m) => m.active).map((m) => m.trade));
    return [...present];
  }, [db.team]);
  const members = db.team.filter((m) => m.active && (trade === 'Everyone' || m.trade === trade));
  const memberIds = new Set(members.map((m) => m.id));

  const dates = view === 'day' ? [date] : weekDates(date);
  const inRange = db.bookings.filter((b) => dates.includes(b.date) && memberIds.has(b.memberId));
  const dayBookings = db.bookings.filter((b) => b.date === date);

  // Hours shown: the workday, widened to fit any booking that day.
  let startMin = timeToMinutes(db.settings.workdayStart || '07:00');
  let endMin = timeToMinutes(db.settings.workdayEnd || '18:00');
  for (const b of dayBookings) {
    startMin = Math.min(startMin, Math.floor(timeToMinutes(b.start) / 60) * 60);
    endMin = Math.max(endMin, Math.ceil(timeToMinutes(b.end) / 60) * 60);
  }
  if (endMin - startMin < 120) endMin = startMin + 120;

  const capFor = (m: TeamMember) => (view === 'day' ? m.weeklyCapacityHours / 5 : m.weeklyCapacityHours);
  const room = members
    .map((m) => {
      const booked = bookedHours(db.bookings, m.id, dates);
      const cap = capFor(m);
      return { m, booked, cap, free: Math.max(0, cap - booked) };
    })
    .sort((a, b) => b.free - a.free);
  const totalBooked = room.reduce((s, r) => s + r.booked, 0);
  const totalCap = room.reduce((s, r) => s + r.cap, 0);
  const inspections = inRange.filter((b) => b.kind === 'Inspection' || b.kind === 'Estimate visit').length;
  const meetings = inRange.filter((b) => b.kind === 'Client meeting').length;

  const move = (b: Booking, patch: { start: string; end: string; memberId: ID; date?: string }) => {
    update('bookings', b.id, patch);
    const who = db.team.find((m) => m.id === patch.memberId)?.name.split(' ')[0];
    toast(`${b.title} → ${patch.date && patch.date !== b.date ? `${fmtDate(patch.date, { weekday: 'short', day: 'numeric' })} ` : ''}${patch.start}–${patch.end}${patch.memberId !== b.memberId ? ` · ${who}` : ''}`);
  };

  const step = view === 'day' ? 1 : 7;
  const d = parseISODate(date);
  const label =
    view === 'day'
      ? d.toLocaleDateString(undefined, { weekday: 'short', day: 'numeric', month: 'short' })
      : `${fmtDate(dates[0])} – ${fmtDate(dates[6])}`;
  const isToday = dates.includes(today());

  return (
    <div className="ops planner">
      <div className="page-head fade-in">
        <div>
          <div className="o-eyebrow">Crew planner</div>
          <h1 className="row" style={{ gap: 10 }}>
            {label}
            {isToday && <span className="badge dark">{view === 'day' ? 'Today' : 'This week'}</span>}
          </h1>
        </div>
        <div className="page-actions">
          <Segmented value={view} onChange={setView} options={[{ value: 'day', label: 'Day' }, { value: 'week', label: 'Week' }]} />
          <button className="btn primary" onClick={() => setModal({ initial: { date } })}>
            <Plus size={15} /> New booking
          </button>
        </div>
      </div>

      <div className="o-planner-toolbar fade-in">
        <div className="row o-date-nav">
          <button className="btn icon" aria-label={view === 'day' ? 'Previous day' : 'Previous week'} onClick={() => setDate(addDays(date, -step))}><ChevronLeft size={16} /></button>
          <button className="btn sm" onClick={() => setDate(today())} disabled={date === today()}>Today</button>
          <button className="btn icon" aria-label={view === 'day' ? 'Next day' : 'Next week'} onClick={() => setDate(addDays(date, step))}><ChevronRight size={16} /></button>
          <label className="o-date-pick btn sm" title="Pick a date">
            <CalendarDays size={14} />
            <input type="date" value={date} aria-label="Pick a date" onChange={(e) => e.target.value && setDate(e.target.value)} />
          </label>
        </div>
        <div className="o-pills" role="tablist" aria-label="Filter by trade">
          {(['Everyone', ...trades] as (Trade | 'Everyone')[]).map((t) => (
            <button key={t} role="tab" aria-selected={trade === t} className={`o-pill ${trade === t ? 'on' : ''}`} onClick={() => setTrade(t)}>
              {t}
            </button>
          ))}
        </div>
      </div>

      <div className="o-planner-grid">
        <Card className="o-planner-main" style={{ padding: 0 }}>
          {view === 'day' ? (
            <>
              <DayTimeline
                date={date}
                members={members}
                bookings={dayBookings}
                project={project}
                startMin={startMin}
                endMin={endMin}
                editable
                minHourWidth={72}
                onOpen={(b) => setModal({ booking: b })}
                onMove={move}
                onEmpty={(memberId, start) => setModal({ initial: { date, memberId, start, end: minutesToTime(timeToMinutes(start) + 120) } })}
              />
              <div className="o-planner-hint tiny muted">
                Drag a block to reschedule (snaps to 15 min) or onto another row to reassign · click an empty slot to book · arrow keys move a focused block
              </div>
            </>
          ) : (
            <WeekGrid
              dates={dates}
              members={members}
              bookings={inRange}
              onOpen={(b) => setModal({ booking: b })}
              onNew={(memberId, day) => setModal({ initial: { date: day, memberId } })}
              onDay={(day) => { setDate(day); setView('day'); }}
              onMove={(b, memberId, day) => move(b, { start: b.start, end: b.end, memberId, date: day })}
            />
          )}
        </Card>

        <aside className="o-planner-side">
          <Card dark className="o-hours-card">
            <div className="muted small">Hours booked · {view === 'day' ? 'day' : 'week'}</div>
            <div className="big-num" style={{ marginTop: 6 }}>
              {fmtHours(totalBooked)} <span className="muted o-of">of {fmtHours(totalCap)}</span>
            </div>
            <div className="o-dark-progress"><span style={{ width: `${Math.min(100, (totalBooked / (totalCap || 1)) * 100)}%` }} /></div>
            <div className="o-hours-stats">
              <div><Clock3 size={14} /><b className="num">{inRange.length}</b><span className="muted">Sessions</span></div>
              <div><ClipboardCheck size={14} /><b className="num">{inspections}</b><span className="muted">Inspections</span></div>
              <div><MessagesSquare size={14} /><b className="num">{meetings}</b><span className="muted">Meetings</span></div>
            </div>
          </Card>
          <Card title="Still has room" subtitle={view === 'day' ? 'Free hours today' : 'Free hours this week'}>
            <div className="list">
              {room.filter((r) => r.free > 0).length === 0 && <div className="muted small">Everyone is fully booked.</div>}
              {room
                .filter((r) => r.free > 0)
                .map((r, i) => (
                  <div className="list-item o-room-item" key={r.m.id}>
                    <Avatar initials={r.m.initials} title={r.m.name} />
                    <div className="grow">
                      <div className="spread">
                        <span className="ellipsis" style={{ fontWeight: 500 }}>{r.m.name}</span>
                        <span className="num small"><b>{fmtHours(r.free)}</b> <span className="muted">free</span></span>
                      </div>
                      <div className="row" style={{ marginTop: 6 }}>
                        <HBar value={r.booked} max={r.cap} accent={i === 0} />
                      </div>
                    </div>
                  </div>
                ))}
            </div>
          </Card>
          <Card title="Legend" className="o-legend-card">
            <div className="o-legend">
              <span><i className="o-lg-solid" /> Site work</span>
              <span><i className="o-lg-soft" /> Inspection · visit</span>
              <span><i className="o-lg-outline" /> Meeting · delivery</span>
              <span><i className="o-lg-link" /> Depends on</span>
            </div>
          </Card>
        </aside>
      </div>

      {modal && <BookingModal key={modal.booking?.id ?? 'new'} booking={modal.booking} initial={modal.initial} onClose={() => setModal(null)} />}
    </div>
  );
}

function WeekGrid({ dates, members, bookings, onOpen, onNew, onDay, onMove }: {
  dates: string[];
  members: TeamMember[];
  bookings: Booking[];
  onOpen: (b: Booking) => void;
  onNew: (memberId: ID, date: string) => void;
  onDay: (date: string) => void;
  onMove: (b: Booking, memberId: ID, date: string) => void;
}) {
  const t = today();
  const { drag, onPointerDown, justDragged } = useColumnDrag((id, col) => {
    const [memberId, day] = col.split('|');
    const b = bookings.find((x) => x.id === id);
    if (b && memberId && day && (b.memberId !== memberId || b.date !== day)) onMove(b, memberId, day);
  });
  const dragged = drag ? bookings.find((b) => b.id === drag.id) : undefined;

  return (
    <div className="o-week-scroll">
      <div className="o-week-grid" style={{ gridTemplateColumns: `minmax(150px, 1.2fr) repeat(7, minmax(104px, 1fr))` }}>
        <div className="wk-corner tiny muted">Team</div>
        {dates.map((d) => {
          const dt = parseISODate(d);
          return (
            <button key={d} className={`wk-day ${d === t ? 'today' : ''}`} onClick={() => onDay(d)} title="Open day view">
              <span className="tiny">{dt.toLocaleDateString(undefined, { weekday: 'short' })}</span>
              <b className="num">{dt.getDate()}</b>
            </button>
          );
        })}
        {members.map((m) => {
          const hrs = bookedHours(bookings, m.id, dates);
          return (
            <div className="wk-row" key={m.id} style={{ display: 'contents' }}>
              <div className="wk-name">
                <Avatar initials={m.initials} title={m.name} />
                <div className="grow" style={{ minWidth: 0 }}>
                  <div className="ellipsis small" style={{ fontWeight: 500 }}>{m.name}</div>
                  <div className="tiny muted num">{fmtHours(hrs)} / {m.weeklyCapacityHours}h</div>
                </div>
              </div>
              {dates.map((d) => {
                const col = `${m.id}|${d}`;
                const list = sortBookings(bookings.filter((b) => b.memberId === m.id && b.date === d));
                return (
                  <div
                    key={d}
                    data-col={col}
                    className={`wk-cell ${d === t ? 'today' : ''} ${drag?.over === col ? 'over' : ''}`}
                    onClick={(e) => {
                      if ((e.target as HTMLElement).closest('.wk-block') || justDragged()) return;
                      onNew(m.id, d);
                    }}
                  >
                    {list.map((b) => {
                      const Icon = KIND_ICON[b.kind];
                      return (
                        <div
                          key={b.id}
                          role="button"
                          tabIndex={0}
                          className={`wk-block kind-${b.kind.replace(/\s+/g, '-').toLowerCase()} ${drag?.id === b.id ? 'o-ghosted' : ''}`}
                          title={`${b.start}–${b.end} · ${b.title}`}
                          onPointerDown={(e) => onPointerDown(e, b.id)}
                          onClick={() => !justDragged() && onOpen(b)}
                          onKeyDown={(e) => (e.key === 'Enter' || e.key === ' ') && (e.preventDefault(), onOpen(b))}
                        >
                          <Icon size={11} />
                          <span className="num tiny">{b.start}</span>
                          <span className="ellipsis">{b.title}</span>
                        </div>
                      );
                    })}
                    <span className="wk-add" aria-hidden><Plus size={12} /></span>
                  </div>
                );
              })}
            </div>
          );
        })}
      </div>
      {!members.length && <div className="empty small">No one matches this filter.</div>}
      {drag && dragged && (
        <div className="wk-block o-drag-ghost" style={{ left: drag.x, top: drag.y, width: drag.w }}>
          <span className="num tiny">{dragged.start}</span>
          <span className="ellipsis">{dragged.title}</span>
        </div>
      )}
    </div>
  );
}
