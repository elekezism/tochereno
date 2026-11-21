import { useNavigate, Link } from 'react-router-dom';
import { ArrowUpRight, CalendarRange, FileText, FileImage, FileSignature, FileBadge, File, MapPin, Plus, Clock3, HardHat, Wallet, Users } from 'lucide-react';
import { useLookup, useStore } from '../data/store';
import type { ProjectDocument } from '../data/types';
import { Avatar, Card, EmptyState, Progress } from '../components/ui';
import { HBar, Sparkline } from '../components/charts';
import { addDays, daysBetween, fmtDate, fmtMoney, lineItemsTotal, parseISODate, startOfWeek, timeToMinutes, today } from '../lib/format';
import DayTimeline from './ops/DayTimeline';
import { KIND_ICON, bookedHours, bookingHours, fmtHours, fmtKb, greeting, nowMinutes, relMinutes, sortBookings, weekDates } from './ops/helpers';
import '../styles/ops.css';

const DOC_ICON: Record<ProjectDocument['kind'], typeof File> = { Drawing: FileImage, Permit: FileBadge, Contract: FileSignature, Photo: FileImage, Other: FileText };

export default function Studio() {
  const { db } = useStore();
  const navigate = useNavigate();
  const project = useLookup('projects');
  const client = useLookup('clients');
  const member = useLookup('team');
  const cur = db.settings.currency;
  const t = today();
  const now = nowMinutes();

  // ---- KPIs
  const invTotal = (i: (typeof db.invoices)[number]) => lineItemsTotal(i.lineItems, i.taxRate).total;
  const ws = startOfWeek(t);
  const weekly = Array.from({ length: 12 }, (_, k) => {
    const from = addDays(ws, -7 * (11 - k));
    const to = addDays(from, 6);
    return db.invoices.filter((i) => i.paidDate && i.paidDate >= from && i.paidDate <= to).reduce((s, i) => s + invTotal(i), 0);
  });
  const collected12 = weekly.reduce((s, v) => s + v, 0);
  const active = db.projects.filter((p) => p.stage === 'In progress' || p.stage === 'Punch list');
  const scheduled = db.projects.filter((p) => p.stage === 'Scheduled').length;
  const todays = db.bookings.filter((b) => b.date === t);
  const activeTeam = db.team.filter((m) => m.active);
  const hoursToday = todays.reduce((s, b) => s + bookingHours(b), 0);
  const capToday = activeTeam.reduce((s, m) => s + m.weeklyCapacityHours / 5, 0);
  const unpaid = db.invoices.filter((i) => i.status === 'Sent' || i.status === 'Overdue');
  const outstanding = unpaid.reduce((s, i) => s + invTotal(i), 0);
  const overdueCount = db.invoices.filter((i) => i.status === 'Overdue' || (i.status === 'Sent' && i.dueDate < t)).length;

  // ---- Next up
  const upcoming = sortBookings(db.bookings.filter((b) => (b.date === t && timeToMinutes(b.start) > now) || b.date > t));
  const next = upcoming[0];
  const after = upcoming.slice(1, 3);
  const nextProject = project(next?.projectId);
  const nextCrew = next ? [...new Set(db.bookings.filter((b) => b.date === next.date && b.projectId === next.projectId).map((b) => b.memberId))] : [];
  if (next && !nextCrew.includes(next.memberId)) nextCrew.unshift(next.memberId);
  const whenLabel = (date: string, start: string) => {
    if (date === t) return relMinutes(timeToMinutes(start) - now);
    if (date === addDays(t, 1)) return `Tomorrow · ${start}`;
    return `${fmtDate(date, { weekday: 'short', day: 'numeric', month: 'short' })} · ${start}`;
  };

  // ---- Fees, last 3 weeks
  const fees = [2, 1, 0].map((k) => {
    const to = addDays(t, -7 * k);
    const from = addDays(to, -6);
    const paid = db.invoices.filter((i) => i.paidDate && i.paidDate >= from && i.paidDate <= to).reduce((s, i) => s + invTotal(i), 0);
    return { from, to, paid };
  });
  const feesTotal = fees.reduce((s, f) => s + f.paid, 0);
  const invoiced21 = db.invoices.filter((i) => i.status !== 'Draft' && i.issueDate >= addDays(t, -20) && i.issueDate <= t).reduce((s, i) => s + invTotal(i), 0);
  const feesMax = Math.max(1, ...fees.map((f) => f.paid));
  let run = 0;
  const feesCurve = Array.from({ length: 22 }, (_, k) => {
    const day = addDays(t, k - 21);
    run += db.invoices.filter((i) => i.paidDate === day).reduce((s, i) => s + invTotal(i), 0);
    return run;
  });
  const recentPaid = db.invoices.filter((i) => i.paidDate && i.paidDate >= addDays(t, -20)).sort((a, b) => (a.paidDate! < b.paidDate! ? 1 : -1)).slice(0, 3);

  // ---- Projects / docs / room
  const openProjects = db.projects.filter((p) => p.stage !== 'Complete').sort((a, b) => (a.endDate < b.endDate ? -1 : 1));
  const docs = [...db.documents].sort((a, b) => (a.uploadedAt < b.uploadedAt ? 1 : -1));
  const drawing = docs.find((d) => d.kind === 'Drawing');
  const week = weekDates(t);
  const room = activeTeam
    .map((m) => ({ m, booked: bookedHours(db.bookings, m.id, week), cap: m.weeklyCapacityHours }))
    .map((r) => ({ ...r, free: Math.max(0, r.cap - r.booked) }))
    .sort((a, b) => b.free - a.free);
  const floorMembers = activeTeam.filter((m) => todays.some((b) => b.memberId === m.id));
  let sMin = 24 * 60;
  let eMin = 0;
  for (const b of todays) {
    sMin = Math.min(sMin, Math.floor(timeToMinutes(b.start) / 60) * 60);
    eMin = Math.max(eMin, Math.ceil(timeToMinutes(b.end) / 60) * 60);
  }
  if (!todays.length) {
    sMin = timeToMinutes(db.settings.workdayStart);
    eMin = timeToMinutes(db.settings.workdayEnd);
  }

  const firstName = db.team[0]?.name.split(' ')[0];

  return (
    <div className="ops studio">
      <div className="o-studio-head fade-in">
        <div>
          <div className="o-eyebrow">{parseISODate(t).toLocaleDateString(undefined, { weekday: 'long', day: 'numeric', month: 'long', year: 'numeric' })}</div>
          <h1>{greeting()}{firstName ? `, ${firstName}` : ''}.</h1>
          <p className="muted" style={{ marginTop: 6 }}>
            {todays.length ? `${todays.length} bookings on the floor today across ${new Set(todays.map((b) => b.projectId)).size} jobs.` : 'Nothing booked on the floor today.'}
          </p>
        </div>
        <div className="page-actions">
          <Link to="/planner" className="btn"><CalendarRange size={14} /> Planner</Link>
          <Link to="/projects?new=1" className="btn primary"><Plus size={15} /> New project</Link>
        </div>
      </div>

      <div className="o-studio-grid o-stagger">
        <Card dark className="span-3 o-kpi">
          <div className="o-label">Collected · 12 weeks</div>
          <div>
            <div className="big-num">{fmtMoney(collected12, cur, true)}</div>
            <div className="o-spark"><Sparkline values={weekly} height={36} /></div>
            <div className="o-sub muted">This week {fmtMoney(weekly[11] ?? 0, cur, true)}</div>
          </div>
        </Card>
        <Card className="span-3 o-kpi">
          <div className="o-label"><HardHat size={13} /> Active jobs</div>
          <div>
            <div className="big-num">{active.length}</div>
            <div className="o-sub">{scheduled} scheduled to start · {db.projects.filter((p) => p.stage === 'Lead' || p.stage === 'Estimating').length} in the pipeline</div>
          </div>
        </Card>
        <Card className="span-3 o-kpi">
          <div className="o-label"><Users size={13} /> Crew booked today</div>
          <div>
            <div className="big-num">{fmtHours(hoursToday)}<span className="muted" style={{ fontSize: 15, fontWeight: 500, letterSpacing: 0 }}> / {fmtHours(capToday)}</span></div>
            <div style={{ marginTop: 10 }}><Progress value={(hoursToday / (capToday || 1)) * 100} /></div>
          </div>
        </Card>
        <Card className="span-3 o-kpi">
          <div className="o-label"><Wallet size={13} /> Outstanding</div>
          <div>
            <div className="big-num">{fmtMoney(outstanding, cur, true)}</div>
            <div className="o-sub">
              {unpaid.length} unpaid invoices{overdueCount ? <> · <span className="o-overdue">{overdueCount} overdue</span></> : null}
            </div>
          </div>
        </Card>

        <Card
          className="span-8"
          title="Today on the floor"
          subtitle={`${floorMembers.length} people · ${fmtHours(hoursToday)} booked`}
          action={<Link to="/planner" className="btn sm">Open planner <ArrowUpRight size={13} /></Link>}
        >
          {todays.length ? (
            <DayTimeline
              compact
              date={t}
              members={floorMembers}
              bookings={todays}
              project={project}
              startMin={sMin}
              endMin={eMin}
              minHourWidth={46}
              onOpen={(b) => navigate(`/planner?open=${b.id}`)}
            />
          ) : (
            <EmptyState icon={<CalendarRange size={28} />} title="No crew booked today" hint="Book crew time in the planner." action={<Link className="btn primary sm" to={`/planner?new=1&date=${t}`}>New booking</Link>} />
          )}
        </Card>

        <Card dark className="span-4 o-next-card">
          <div className="spread">
            <div className="muted small">Next up</div>
            {next && <span className="o-countdown"><Clock3 size={12} /> {whenLabel(next.date, next.start)}</span>}
          </div>
          {next ? (
            <>
              <div>
                <div className="o-next-time num">{next.start} – {next.end} · {next.kind}</div>
                <div className="o-next-title" style={{ marginTop: 4 }}>{next.title}</div>
                <div className="row small muted" style={{ marginTop: 8 }}>
                  <MapPin size={13} /> <span className="ellipsis">{nextProject?.address || nextProject?.name || '—'}</span>
                </div>
              </div>
              <div className="spread">
                <div className="avatar-stack">
                  {nextCrew.slice(0, 4).map((id) => {
                    const m = member(id);
                    return m ? <Avatar key={id} initials={m.initials} title={m.name} /> : null;
                  })}
                </div>
                <button className="btn sm" onClick={() => navigate(`/planner?open=${next.id}`)}>Open</button>
              </div>
              <div style={{ marginTop: 'auto' }}>
                <div className="muted tiny" style={{ marginBottom: 2, textTransform: 'uppercase', letterSpacing: '.06em' }}>After that</div>
                {after.length === 0 && <div className="muted small" style={{ paddingTop: 8 }}>Nothing else booked.</div>}
                {after.map((b) => {
                  const Icon = KIND_ICON[b.kind];
                  return (
                    <button key={b.id} className="o-after-item" style={{ width: '100%', background: 'none', border: 0, borderTop: '1px solid var(--inverse-2)', color: 'inherit', cursor: 'pointer', textAlign: 'left', padding: '9px 0' }} onClick={() => navigate(`/planner?open=${b.id}`)}>
                      <span className="num">{b.date === t ? b.start : fmtDate(b.date, { weekday: 'short' })}</span>
                      <Icon size={13} style={{ opacity: 0.6, flex: 'none' }} />
                      <span className="ellipsis grow">{b.title}</span>
                      <span className="muted tiny">{member(b.memberId)?.name.split(' ')[0]}</span>
                    </button>
                  );
                })}
              </div>
            </>
          ) : (
            <div className="muted small">Nothing coming up. <Link className="o-link" to={`/planner?new=1&date=${t}`}>Book something</Link></div>
          )}
        </Card>

        <Card className="span-4" title="Fees, last 3 weeks" subtitle="Payments received">
          <div className="big-num">{fmtMoney(feesTotal, cur)}</div>
          <div className="small muted" style={{ marginTop: 2 }}>Invoiced {fmtMoney(invoiced21, cur, true)} · outstanding {fmtMoney(outstanding, cur, true)}</div>
          <div className="o-fees-curve" aria-hidden><Sparkline values={feesCurve} height={54} /></div>
          <div className="o-fees-bars" aria-label="Weekly payments">
            {fees.map((f, i) => (
              <div key={f.to} title={`${fmtDate(f.from)} – ${fmtDate(f.to)}: ${fmtMoney(f.paid, cur)}`}>
                <i style={{ width: `${Math.max(4, (f.paid / feesMax) * 100)}%` }} />
                <span className="tiny muted">{i === 2 ? 'This week' : `${fmtDate(f.from)}`}</span>
                <b className="num small">{fmtMoney(f.paid, cur, true)}</b>
              </div>
            ))}
          </div>
          {recentPaid.length > 0 && (
            <div style={{ marginTop: 12 }}>
              {recentPaid.map((i) => (
                <Link key={i.id} to={`/invoices/${i.id}`} className="o-file-row small">
                  <span className="grow ellipsis"><b>{i.number}</b> <span className="muted">· {client(i.clientId)?.name}</span></span>
                  <span className="num">{fmtMoney(invTotal(i), cur)}</span>
                </Link>
              ))}
            </div>
          )}
        </Card>

        <Card className="span-8" title="All projects" subtitle={`${openProjects.length} open`} action={<Link to="/projects" className="btn sm">View all <ArrowUpRight size={13} /></Link>}>
          {openProjects.length === 0 && <EmptyState title="No open projects" action={<Link className="btn primary sm" to="/projects?new=1">New project</Link>} />}
          <div>
            {openProjects.slice(0, 6).map((p) => {
              const late = p.endDate < t;
              const days = daysBetween(t, p.endDate);
              return (
                <Link key={p.id} to={`/projects/${p.id}`} className="o-proj-row">
                  <div style={{ minWidth: 0 }}>
                    <div className="o-proj-name ellipsis" style={{ fontWeight: 500 }}>{p.name}</div>
                    <div className="tiny muted ellipsis">{client(p.clientId)?.name ?? 'No client'} · {p.stage}</div>
                  </div>
                  <Progress value={p.progress} />
                  <span className="num small" style={{ textAlign: 'right' }}>{p.progress}%</span>
                  <span className={`num tiny o-due ${late ? 'o-overdue' : 'muted'}`} style={{ textAlign: 'right' }} title={late ? 'Past due date' : `${days} days left`}>{fmtDate(p.endDate)}</span>
                </Link>
              );
            })}
          </div>
        </Card>

        <Card className="span-4" title="Latest drawing" subtitle={drawing ? `${project(drawing.projectId)?.name ?? ''}` : undefined}>
          {drawing ? (
            <>
              <div className="o-drawing o-zoom-in">
                {drawing.dataUrl?.startsWith('data:image') ? <img src={drawing.dataUrl} alt={drawing.name} /> : <Blueprint />}
              </div>
              <div className="spread" style={{ marginTop: 12 }}>
                <div style={{ minWidth: 0 }}>
                  <div className="ellipsis small" style={{ fontWeight: 600 }}>{drawing.name}</div>
                  <div className="tiny muted">{fmtDate(drawing.uploadedAt)} · {fmtKb(drawing.sizeKb)}</div>
                </div>
                <Link className="btn sm" to={`/projects/${drawing.projectId}?tab=documents`}>Open</Link>
              </div>
            </>
          ) : (
            <EmptyState icon={<FileImage size={28} />} title="No drawings yet" hint="Upload one from a project’s Documents tab." />
          )}
        </Card>

        <Card className="span-4" title="Who has room this week" subtitle="Booked vs. weekly capacity">
          <div className="list">
            {room.map((r, i) => (
              <div key={r.m.id} className="list-item" style={{ gap: 10 }}>
                <Avatar initials={r.m.initials} title={r.m.name} />
                <div className="grow">
                  <div className="spread small">
                    <span className="ellipsis" style={{ fontWeight: 500 }}>{r.m.name}</span>
                    <span className="num muted">{fmtHours(r.free)} free</span>
                  </div>
                  <div className="row" style={{ marginTop: 5 }}><HBar value={r.booked} max={r.cap} accent={i === 0} /></div>
                </div>
              </div>
            ))}
            {!room.length && <div className="muted small">No active team members.</div>}
          </div>
        </Card>

        <Card className="span-4" title="Recent files">
          {docs.length === 0 && <EmptyState title="No files yet" />}
          {docs.slice(0, 6).map((d) => {
            const Icon = DOC_ICON[d.kind];
            return (
              <Link key={d.id} to={`/projects/${d.projectId}?tab=documents`} className="o-file-row">
                <span className="o-icon-chip"><Icon size={15} /></span>
                <div className="grow">
                  <div className="ellipsis small" style={{ fontWeight: 500 }}>{d.name}</div>
                  <div className="tiny muted ellipsis">{project(d.projectId)?.name} · {fmtDate(d.uploadedAt)}</div>
                </div>
                <span className="tiny muted num">{fmtKb(d.sizeKb)}</span>
              </Link>
            );
          })}
        </Card>
      </div>
    </div>
  );
}

// A stylised floor plan used as the preview for drawings that aren't images.
function Blueprint() {
  return (
    <svg viewBox="0 0 320 200" aria-hidden>
      <defs>
        <pattern id="bp-grid" width="16" height="16" patternUnits="userSpaceOnUse">
          <path d="M16 0H0V16" fill="none" stroke="currentColor" strokeOpacity=".06" />
        </pattern>
      </defs>
      <rect width="320" height="200" fill="url(#bp-grid)" />
      <g fill="none" stroke="currentColor" strokeLinecap="square">
        <path d="M40 30H280V170H40Z" strokeWidth="4" />
        <path d="M150 30V105M150 135V170M40 105H120M150 105H210M240 105H280M210 30V105" strokeWidth="2.5" />
        <path d="M120 105A30 30 0 0 1 150 135" strokeWidth="1" strokeOpacity=".5" />
        <path d="M210 105A30 30 0 0 0 240 75" strokeWidth="1" strokeOpacity=".5" transform="translate(0 0)" />
        <path d="M60 18H260" strokeWidth="1" strokeOpacity=".45" />
        <path d="M60 14V22M260 14V22" strokeWidth="1" strokeOpacity=".45" />
        <path d="M292 30V170M288 30H296M288 170H296" strokeWidth="1" strokeOpacity=".45" />
        <rect x="165" y="120" width="60" height="34" rx="3" strokeWidth="1.2" strokeOpacity=".6" />
        <rect x="52" y="42" width="24" height="52" rx="2" strokeWidth="1.2" strokeOpacity=".6" />
        <circle cx="255" cy="138" r="12" strokeWidth="1.2" strokeOpacity=".6" />
      </g>
      <g fill="currentColor" fontSize="8" fontFamily="inherit" opacity=".55">
        <text x="160" y="13" textAnchor="middle">24′ 0″</text>
        <text x="84" y="72">Kitchen</text>
        <text x="168" y="72">Dining</text>
        <text x="62" y="145">Bath</text>
        <text x="168" y="166">Living</text>
      </g>
      <circle cx="245" cy="52" r="5" fill="var(--accent)" />
    </svg>
  );
}
