import { Hammer, ClipboardCheck, Truck, MessagesSquare, Ruler, type LucideIcon } from 'lucide-react';
import type { Booking, DB, ID, TaskStatus } from '../../data/types';
import { addDays, hoursBetween, lineItemsTotal, startOfWeek, timeToMinutes } from '../../lib/format';
import { rateMap } from '../biz/util';

// Shared calculations and small helpers for the pages owned by ops-a.

export const BOOKING_KINDS: Booking['kind'][] = ['Site work', 'Inspection', 'Delivery', 'Client meeting', 'Estimate visit'];

export const KIND_ICON: Record<Booking['kind'], LucideIcon> = {
  'Site work': Hammer,
  Inspection: ClipboardCheck,
  Delivery: Truck,
  'Client meeting': MessagesSquare,
  'Estimate visit': Ruler,
};

export const TASK_COLUMNS: { status: TaskStatus; label: string }[] = [
  { status: 'todo', label: 'To do' },
  { status: 'doing', label: 'Doing' },
  { status: 'done', label: 'Done' },
];

export function projectCosts(db: DB, projectId: ID) {
  const rate = rateMap(db);
  const expenses = db.expenses.filter((e) => e.projectId === projectId).reduce((s, e) => s + e.amount, 0);
  const entries = db.timeEntries.filter((t) => t.projectId === projectId);
  const hours = entries.reduce((s, t) => s + t.hours, 0);
  const labour = entries.reduce((s, t) => s + t.hours * (rate.get(t.memberId) ?? 0), 0);
  const project = db.projects.find((p) => p.id === projectId);
  const contract = project?.contractValue ?? 0;
  const actual = expenses + labour;
  const margin = contract - actual;
  const invoiced = db.invoices
    .filter((i) => i.projectId === projectId && i.status !== 'Draft')
    .reduce((s, i) => s + lineItemsTotal(i.lineItems, i.taxRate).total, 0);
  return { expenses, labour, hours, actual, contract, budget: project?.budget ?? 0, margin, marginPct: contract ? (margin / contract) * 100 : 0, invoiced };
}

export function bookingHours(b: Booking) {
  return hoursBetween(b.start, b.end);
}

export function weekDates(iso: string): string[] {
  const s = startOfWeek(iso);
  return Array.from({ length: 7 }, (_, i) => addDays(s, i));
}

export function bookedHours(bookings: Booking[], memberId: ID, dates: string[]) {
  const set = new Set(dates);
  return bookings.filter((b) => b.memberId === memberId && set.has(b.date)).reduce((s, b) => s + bookingHours(b), 0);
}

export function nowMinutes() {
  const d = new Date();
  return d.getHours() * 60 + d.getMinutes();
}

export function relMinutes(min: number): string {
  if (min <= 0) return 'now';
  if (min < 60) return `in ${min} min`;
  const h = Math.floor(min / 60);
  const m = min % 60;
  return m ? `in ${h} h ${m} min` : `in ${h} h`;
}

export function sortBookings(list: Booking[]) {
  return [...list].sort((a, b) => (a.date === b.date ? timeToMinutes(a.start) - timeToMinutes(b.start) : a.date < b.date ? -1 : 1));
}

export function greeting() {
  const h = new Date().getHours();
  return h < 12 ? 'Good morning' : h < 18 ? 'Good afternoon' : 'Good evening';
}

export function fmtHours(h: number) {
  return `${Math.round(h * 10) / 10}h`;
}

export function fmtKb(kb: number) {
  return kb >= 1024 ? `${(kb / 1024).toFixed(1)} MB` : `${Math.round(kb)} KB`;
}

export function matches(q: string, ...fields: (string | number | undefined)[]) {
  const needle = q.trim().toLowerCase();
  if (!needle) return false;
  return fields.some((f) => f !== undefined && String(f).toLowerCase().includes(needle));
}
