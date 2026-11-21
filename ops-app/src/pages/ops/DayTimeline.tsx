import { useLayoutEffect, useMemo, useRef, useState, type KeyboardEvent, type MouseEvent, type PointerEvent } from 'react';
import type { Booking, ID, Project, TeamMember } from '../../data/types';
import { Avatar } from '../../components/ui';
import { clamp, minutesToTime, timeToMinutes, today } from '../../lib/format';
import { KIND_ICON, bookingHours, fmtHours, nowMinutes } from './helpers';

// Day timeline: hours across the top, one row per member, bookings as pills,
// orthogonal connector lines from a booking's `dependsOn` to the booking.
// Editable mode adds pointer drag (x = time, snapped to 15 min; y = member).

export interface MovePatch {
  start: string;
  end: string;
  memberId: ID;
}

interface Props {
  date: string;
  members: TeamMember[];
  bookings: Booking[];
  project: (id?: ID) => Project | undefined;
  startMin: number;
  endMin: number;
  compact?: boolean;
  editable?: boolean;
  minHourWidth?: number;
  onOpen?: (b: Booking) => void;
  onMove?: (b: Booking, patch: MovePatch) => void;
  onEmpty?: (memberId: ID, start: string) => void;
}

interface Drag {
  id: ID;
  start: number;
  memberId: ID;
}

const SNAP = 15;

export function elbowPath(x1: number, y1: number, x2: number, y2: number): string {
  if (Math.abs(y1 - y2) < 1) return `M${x1},${y1} H${x2}`;
  const dir = y2 > y1 ? 1 : -1;
  if (x2 - x1 >= 14) {
    const m = x1 + Math.min(18, (x2 - x1) / 2);
    const r = Math.min(7, Math.abs(y2 - y1) / 2, (x2 - x1) / 4);
    return `M${x1},${y1} H${m - r} Q${m},${y1} ${m},${y1 + dir * r} V${y2 - dir * r} Q${m},${y2} ${m + r},${y2} H${x2}`;
  }
  // Child starts before the parent ends: step out, across, and back in.
  const ym = (y1 + y2) / 2;
  return `M${x1},${y1} H${x1 + 8} V${ym} H${x2 - 8} V${y2} H${x2}`;
}

export default function DayTimeline({ date, members, bookings, project, startMin, endMin, compact, editable, minHourWidth = 64, onOpen, onMove, onEmpty }: Props) {
  const scrollRef = useRef<HTMLDivElement>(null);
  const namesRef = useRef<HTMLDivElement>(null);
  const trackRef = useRef<HTMLDivElement>(null);
  const [hw, setHw] = useState(minHourWidth);
  const [drag, setDrag] = useState<Drag | null>(null);
  const dragLatest = useRef<Drag | null>(null);
  const ptr = useRef<{ id: ID; sx: number; sy: number; start: number; dur: number; memberId: ID; active: boolean } | null>(null);

  const hours = Math.max(1, (endMin - startMin) / 60);

  useLayoutEffect(() => {
    const el = scrollRef.current;
    if (!el) return;
    const measure = () => {
      const avail = el.clientWidth - (namesRef.current?.offsetWidth ?? 0) - 2;
      setHw(Math.max(minHourWidth, Math.floor((avail / hours) * 10) / 10));
    };
    measure();
    const ro = new ResizeObserver(measure);
    ro.observe(el);
    return () => ro.disconnect();
  }, [hours, minHourWidth]);

  const LANE = compact ? 30 : 50;
  const BLOCK = compact ? 24 : 38;
  const PAD = compact ? 6 : 10;
  const HEAD = compact ? 24 : 34;
  const trackW = Math.round(hours * hw);

  const layout = useMemo(() => {
    const memberIds = new Set(members.map((m) => m.id));
    const eff = bookings
      .map((b) => (drag && b.id === drag.id ? { ...b, start: minutesToTime(drag.start), end: minutesToTime(drag.start + (timeToMinutes(b.end) - timeToMinutes(b.start))), memberId: drag.memberId } : b))
      .filter((b) => memberIds.has(b.memberId));
    const pos = new Map<ID, { x: number; y: number; w: number; b: Booking }>();
    const rows: { member: TeamMember; top: number; height: number; hours: number }[] = [];
    let top = HEAD;
    for (const m of members) {
      const mine = eff.filter((b) => b.memberId === m.id).sort((a, b) => timeToMinutes(a.start) - timeToMinutes(b.start));
      const laneEnds: number[] = [];
      const lanes = new Map<ID, number>();
      for (const b of mine) {
        const s = timeToMinutes(b.start);
        let lane = laneEnds.findIndex((end) => end <= s);
        if (lane === -1) {
          lane = laneEnds.length;
          laneEnds.push(0);
        }
        laneEnds[lane] = timeToMinutes(b.end);
        lanes.set(b.id, lane);
      }
      const n = Math.max(1, laneEnds.length);
      const height = PAD * 2 + n * LANE - (LANE - BLOCK);
      for (const b of mine) {
        const s = clamp(timeToMinutes(b.start), startMin, endMin);
        const e = clamp(timeToMinutes(b.end), startMin, endMin);
        pos.set(b.id, { x: ((s - startMin) / 60) * hw, w: Math.max(6, ((e - s) / 60) * hw), y: top + PAD + (lanes.get(b.id) ?? 0) * LANE, b });
      }
      rows.push({ member: m, top, height, hours: mine.reduce((sum, b) => sum + bookingHours(b), 0) });
      top += height;
    }
    return { pos, rows, height: top };
  }, [bookings, members, drag, hw, startMin, endMin, HEAD, PAD, LANE, BLOCK]);

  const rowAt = (clientY: number) => {
    const rect = trackRef.current?.getBoundingClientRect();
    if (!rect || !layout.rows.length) return undefined;
    const y = clientY - rect.top;
    return layout.rows.find((r) => y >= r.top && y < r.top + r.height) ?? (y < HEAD + 1 ? layout.rows[0] : layout.rows[layout.rows.length - 1]);
  };

  const onDown = (e: PointerEvent<HTMLDivElement>, b: Booking) => {
    if (!editable || e.button !== 0) return;
    e.currentTarget.setPointerCapture(e.pointerId);
    ptr.current = { id: b.id, sx: e.clientX, sy: e.clientY, start: timeToMinutes(b.start), dur: timeToMinutes(b.end) - timeToMinutes(b.start), memberId: b.memberId, active: false };
  };
  const onPMove = (e: PointerEvent<HTMLDivElement>) => {
    const p = ptr.current;
    if (!p) return;
    const dx = e.clientX - p.sx;
    const dy = e.clientY - p.sy;
    if (!p.active && Math.hypot(dx, dy) < 4) return;
    p.active = true;
    const raw = p.start + (dx / hw) * 60;
    const start = clamp(Math.round(raw / SNAP) * SNAP, startMin, Math.max(startMin, endMin - p.dur));
    const row = Math.abs(dy) > 8 ? rowAt(e.clientY) : undefined;
    const next = { id: p.id, start, memberId: row ? row.member.id : p.memberId };
    dragLatest.current = next;
    setDrag(next);
  };
  const onUp = (b: Booking) => {
    const p = ptr.current;
    ptr.current = null;
    if (!p) return;
    if (!p.active) {
      onOpen?.(b);
      return;
    }
    const d = dragLatest.current;
    dragLatest.current = null;
    setDrag(null);
    if (d && (d.start !== p.start || d.memberId !== p.memberId)) {
      onMove?.(b, { start: minutesToTime(d.start), end: minutesToTime(d.start + p.dur), memberId: d.memberId });
    }
  };
  const onCancel = () => {
    ptr.current = null;
    dragLatest.current = null;
    setDrag(null);
  };

  const onKey = (e: KeyboardEvent<HTMLDivElement>, b: Booking) => {
    if (e.key === 'Enter' || e.key === ' ') {
      e.preventDefault();
      onOpen?.(b);
      return;
    }
    if (!editable || !onMove) return;
    const s = timeToMinutes(b.start);
    const dur = timeToMinutes(b.end) - s;
    if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') {
      e.preventDefault();
      const ns = clamp(s + (e.key === 'ArrowLeft' ? -SNAP : SNAP), startMin, endMin - dur);
      if (ns !== s) onMove(b, { start: minutesToTime(ns), end: minutesToTime(ns + dur), memberId: b.memberId });
    }
    if (e.key === 'ArrowUp' || e.key === 'ArrowDown') {
      e.preventDefault();
      const i = members.findIndex((m) => m.id === b.memberId);
      const target = members[i + (e.key === 'ArrowUp' ? -1 : 1)];
      if (target) onMove(b, { start: b.start, end: b.end, memberId: target.id });
    }
  };

  const onTrackClick = (e: MouseEvent<HTMLDivElement>) => {
    if (!onEmpty || (e.target as HTMLElement).closest('.tl-block')) return;
    const rect = trackRef.current!.getBoundingClientRect();
    const row = rowAt(e.clientY);
    if (!row || e.clientY - rect.top < HEAD) return;
    const min = clamp(Math.floor((startMin + ((e.clientX - rect.left) / hw) * 60) / 30) * 30, startMin, endMin - 60);
    onEmpty(row.member.id, minutesToTime(min));
  };

  const hourMarks = [];
  for (let m = Math.ceil(startMin / 60) * 60; m <= endMin; m += 60) hourMarks.push(m);
  const isToday = date === today();
  const now = nowMinutes();
  const showNow = isToday && now >= startMin && now <= endMin;
  const nowX = ((now - startMin) / 60) * hw;

  const connectors: { key: string; d: string; x1: number; y1: number; x2: number; y2: number; active: boolean }[] = [];
  for (const { b, x, y } of layout.pos.values()) {
    if (!b.dependsOn) continue;
    const parent = layout.pos.get(b.dependsOn);
    if (!parent) continue;
    const x1 = parent.x + parent.w;
    const y1 = parent.y + BLOCK / 2;
    const x2 = x;
    const y2 = y + BLOCK / 2;
    connectors.push({ key: `${parent.b.id}-${b.id}`, d: elbowPath(x1, y1, x2, y2), x1, y1, x2, y2, active: !!drag && (drag.id === b.id || drag.id === parent.b.id) });
  }

  return (
    <div className={`tl ${compact ? 'compact' : ''} ${editable ? 'editable' : ''}`}>
      <div className="tl-scroll" ref={scrollRef}>
        <div className="tl-grid" style={{ gridTemplateColumns: `auto ${trackW}px` }}>
          <div className="tl-names" ref={namesRef}>
            <div style={{ height: HEAD }} />
            {layout.rows.map((r) => (
              <div key={r.member.id} className="tl-name" style={{ height: r.height }}>
                <Avatar initials={r.member.initials} title={r.member.name} />
                <div className="tl-name-text">
                  <div className="ellipsis">{compact ? r.member.name.split(' ')[0] : r.member.name}</div>
                  {!compact && <div className="tiny muted num">{fmtHours(r.hours)} · {r.member.trade}</div>}
                </div>
              </div>
            ))}
          </div>
          <div className="tl-track" ref={trackRef} style={{ width: trackW, height: layout.height }} onClick={onTrackClick}>
            {hourMarks.map((m) => {
              const x = ((m - startMin) / 60) * hw;
              return (
                <div key={m} className="tl-hour" style={{ left: x, top: 0, height: layout.height }}>
                  {m < endMin && <span className="tiny muted num">{minutesToTime(m)}</span>}
                </div>
              );
            })}
            {layout.rows.map((r, i) => (
              <div key={r.member.id} className={`tl-row ${i % 2 ? 'alt' : ''}`} style={{ top: r.top, height: r.height }} />
            ))}
            <svg className="tl-links" width={trackW} height={layout.height} aria-hidden>
              {connectors.map((c) => (
                <g key={c.key} className={c.active ? 'on' : ''}>
                  <path d={c.d} />
                  <circle cx={c.x1} cy={c.y1} r={2.6} />
                  <circle cx={c.x2} cy={c.y2} r={2.6} />
                </g>
              ))}
            </svg>
            {showNow && (
              <div className="tl-now" style={{ left: nowX, top: HEAD - 4, height: layout.height - HEAD + 4 }}>
                <span />
              </div>
            )}
            {[...layout.pos.values()].map(({ b, x, y, w }) => {
              const Icon = KIND_ICON[b.kind];
              const dragging = drag?.id === b.id;
              const p = project(b.projectId);
              const label = `${b.title} · ${b.start}–${b.end}${p ? ` · ${p.name}` : ''}`;
              return (
                <div
                  key={b.id}
                  className={`tl-block kind-${b.kind.replace(/\s+/g, '-').toLowerCase()} ${dragging ? 'dragging' : ''}`}
                  style={{ left: x, top: y, width: w, height: BLOCK }}
                  role="button"
                  tabIndex={0}
                  title={label}
                  aria-label={`${label}. ${editable ? 'Drag or use arrow keys to move; Enter to edit.' : 'Open in planner.'}`}
                  data-booking={b.id}
                  onPointerDown={(e) => onDown(e, b)}
                  onPointerMove={onPMove}
                  onPointerUp={() => (editable ? onUp(b) : undefined)}
                  onPointerCancel={onCancel}
                  onClick={() => !editable && onOpen?.(b)}
                  onKeyDown={(e) => onKey(e, b)}
                >
                  {w >= 64 && <Icon size={compact ? 11 : 13} className="tl-ico" />}
                  <span className="ellipsis grow">{b.title}</span>
                  {!compact && w > 150 && <span className="tl-time num">{b.start}</span>}
                  {dragging && (
                    <span className="tl-tip num">
                      {b.start}–{b.end}
                      {drag && drag.memberId !== ptr.current?.memberId ? ` · ${members.find((m) => m.id === drag.memberId)?.name.split(' ')[0] ?? ''}` : ''}
                    </span>
                  )}
                </div>
              );
            })}
            {!layout.rows.length && <div className="tl-empty muted small">No one matches this filter.</div>}
          </div>
        </div>
      </div>
    </div>
  );
}
