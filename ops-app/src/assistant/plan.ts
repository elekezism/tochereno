// Turns the assistant model's actions (see assistant/SCHEMA.md) into reviewable
// steps. Each step shows what will happen, lets the user fix any name the app could
// not match (choices), and only writes to the store when the user confirms.

import type { Store } from '../data/store';
import type { Booking, Client, DB, ExpenseCategory, ID, Project, ProjectStage, ProjectType, TeamMember } from '../data/types';
import { EXPENSE_CATEGORIES, PROJECT_STAGES } from '../data/types';
import { addDays, fmtDate, fmtMoney, initialsOf, minutesToTime, parseISODate, startOfWeek, timeToMinutes, today, toISODate } from '../lib/format';
import { invoiceStatus, invoiceTotal, isOpenInvoice, labourCost, nextNumber, workerBalance } from '../pages/biz/util';

export type Action = { type: string; [key: string]: unknown };

export interface Choice {
  key: 'project' | 'worker' | 'client' | 'assignee';
  label: string;
  value: string; // record id, "new:<name>", or "" (none)
  options: { value: string; label: string }[];
  required: boolean;
}

export interface Step {
  id: string;
  title: string;
  lines: string[];
  choices: Choice[];
  /** Set for answers (queries, help): nothing to confirm. */
  answer?: string;
  /** Problem that blocks confirming (e.g. missing amount). */
  error?: string;
  apply?: (store: Store, values: Record<string, string>) => { text: string; link?: string };
}

// ---------------------------------------------------------------- matching

export function norm(s: string): string {
  return s
    .normalize('NFD')
    .replace(/[\u0300-\u036f]/g, '') // café -> cafe
    .toLowerCase()
    .replace(/[’']/g, '')
    .replace(/[^a-z0-9]+/g, ' ')
    .trim();
}

function bigrams(s: string): string[] {
  const t = ` ${s} `;
  const out: string[] = [];
  for (let i = 0; i < t.length - 1; i++) out.push(t.slice(i, i + 2));
  return out;
}

/** Share of the words in `query` that start a word in `target` ("wren st cafe" vs "wren street cafe fit out" = 1). */
function wordCoverage(query: string, target: string): number {
  const q = query.split(' ').filter((w) => w.length >= 2);
  const t = target.split(' ');
  if (!q.length) return 0;
  return q.filter((w) => t.some((x) => x.startsWith(w))).length / q.length;
}

/** 0..1 similarity; tolerant of missing apostrophes, case, small typos and extra words.
 *  `prefixWords` also accepts abbreviations (st → street); used for project names only. */
export function similarity(a: string, b: string, prefixWords = false): number {
  const x = norm(a);
  const y = norm(b);
  if (!x || !y) return 0;
  if (x === y) return 1;
  const xs = x.replace(/ /g, '');
  const ys = y.replace(/ /g, '');
  if (xs === ys) return 0.98;
  if (` ${y} `.includes(` ${x} `) || ` ${x} `.includes(` ${y} `)) return 0.9; // "gate" in "belindas gate"
  const A = bigrams(x);
  const B = bigrams(y);
  const counts = new Map<string, number>();
  for (const g of B) counts.set(g, (counts.get(g) ?? 0) + 1);
  let hit = 0;
  for (const g of A) {
    const c = counts.get(g) ?? 0;
    if (c > 0) {
      hit++;
      counts.set(g, c - 1);
    }
  }
  const dice = (2 * hit) / (A.length + B.length);
  return prefixWords && x.includes(' ') ? Math.max(dice, 0.88 * wordCoverage(x, y)) : dice;
}

function best<T>(name: string, rows: T[], keys: (r: T) => string[], threshold: number, prefixWords = false): T | undefined {
  let top: T | undefined;
  let score = threshold;
  for (const r of rows) {
    for (const k of keys(r)) {
      const s = similarity(name, k, prefixWords);
      if (s > score || (s === score && !top)) {
        top = r;
        score = s;
      }
    }
  }
  return top;
}

export function findProject(db: DB, name?: string): Project | undefined {
  if (!name) return undefined;
  const clientName = (id: ID) => db.clients.find((c) => c.id === id)?.name ?? '';
  // Also match "<client first name>'s <thing>" against project names like "Mill Lane kitchen".
  return best(name, db.projects, (p) => [p.name, `${clientName(p.clientId).split(' ')[0]}s ${p.name}`, p.address], 0.72, true);
}

export function findMember(db: DB, name?: string): TeamMember | undefined {
  if (!name) return undefined;
  return best(name, db.team, (m) => [m.name, m.name.split(' ')[0]!, m.initials], 0.8);
}

export function findClient(db: DB, name?: string): Client | undefined {
  if (!name) return undefined;
  return best(name, db.clients, (c) => [c.name, c.company ?? '', c.name.split(' ')[0]!], 0.8);
}

// ---------------------------------------------------------------- values

const DAYS = ['sun', 'mon', 'tue', 'wed', 'thu', 'fri', 'sat'];

/** Resolves the model's date words. Unknown words fall back to today. */
export function resolveDate(token: unknown, base = today()): string {
  const t = String(token ?? 'today').toLowerCase().trim();
  if (t === 'today' || !t) return base;
  if (t === 'yesterday') return addDays(base, -1);
  if (t === 'tomorrow') return addDays(base, 1);
  const rel = /^(last|next)_(sun|mon|tue|wed|thu|fri|sat)$/.exec(t);
  if (rel) {
    const target = DAYS.indexOf(rel[2]!);
    const cur = parseISODate(base).getDay();
    if (rel[1] === 'last') return addDays(base, -(((cur - target + 7) % 7) || 7));
    return addDays(base, ((target - cur + 7) % 7) || 7);
  }
  const md = /^(\d{1,2})-(\d{1,2})$/.exec(t);
  if (md) {
    const year = parseISODate(base).getFullYear();
    for (const y of [year, year - 1, year + 1]) {
      const d = new Date(y, Number(md[1]) - 1, Number(md[2]));
      const iso = toISODate(d);
      const diff = (d.getTime() - parseISODate(base).getTime()) / 86400000;
      if (diff >= -300 && diff <= 65) return iso;
    }
  }
  if (/^\d{4}-\d{2}-\d{2}$/.test(t)) return t;
  return base;
}

const num = (v: unknown): number | undefined => {
  const n = typeof v === 'number' ? v : typeof v === 'string' ? Number(v.replace(/[$,\s]/g, '')) : NaN;
  return Number.isFinite(n) ? n : undefined;
};
const str = (v: unknown): string | undefined => (typeof v === 'string' && v.trim() ? v.trim() : undefined);
const time = (v: unknown): string | undefined => (typeof v === 'string' && /^\d{1,2}:\d{2}$/.test(v) ? v.padStart(5, '0') : undefined);

function titleCase(s: string): string {
  return s.replace(/\b([a-z])/g, (m) => m.toUpperCase());
}

function guessType(name: string): ProjectType {
  const n = name.toLowerCase();
  if (/deck|patio|pergola|fence|gate|porch|walkway|wall|carport|yard/.test(n)) return 'Deck & outdoor';
  if (/kitchen|bath|laundry/.test(n)) return 'Kitchen & bath';
  if (/repair|fix|gutter/.test(n)) return 'Repair';
  if (/addition|sunroom|attic|loft/.test(n)) return 'Addition';
  if (/adu|shed|garage|new build/.test(n)) return 'New build';
  if (/cafe|café|office|shop|store|restaurant/.test(n)) return 'Commercial';
  return 'Renovation';
}

/** "Belinda's gate" -> "Belinda" */
export function ownerFromProjectName(name: string): string | undefined {
  const m = /^(.+?)['’]s\s/.exec(name);
  return m ? m[1]!.trim() : undefined;
}

// ---------------------------------------------------------------- choices

function projectChoice(db: DB, name: string | undefined, required: boolean, fallback?: ID): Choice {
  const match = findProject(db, name);
  const active = db.projects.filter((p) => p.stage !== 'Complete' || p.id === match?.id);
  const options = active.map((p) => ({ value: p.id, label: p.name }));
  if (name && !match) options.unshift({ value: `new:${name}`, label: `New project: ${name}` });
  if (!required) options.unshift({ value: '', label: 'No project' });
  const value = match?.id ?? (name ? `new:${name}` : fallback ?? (required ? '' : ''));
  return { key: 'project', label: 'Project', value, options, required };
}

function memberChoice(db: DB, name: string | undefined, key: 'worker' | 'assignee', required: boolean): Choice {
  const match = findMember(db, name);
  const options = db.team.filter((m) => m.active || m.id === match?.id).map((m) => ({ value: m.id, label: m.name }));
  if (name && !match) options.unshift({ value: `new:${titleCase(name)}`, label: `New team member: ${titleCase(name)}` });
  if (!required) options.unshift({ value: '', label: 'Nobody' });
  return { key, label: key === 'worker' ? 'Worker' : 'Assignee', value: match?.id ?? (name ? `new:${titleCase(name)}` : ''), options, required };
}

function clientChoice(db: DB, name: string | undefined, required: boolean): Choice {
  const match = findClient(db, name);
  const options = db.clients.map((c) => ({ value: c.id, label: c.company ? `${c.name} · ${c.company}` : c.name }));
  if (name && !match) options.unshift({ value: `new:${titleCase(name)}`, label: `New client: ${titleCase(name)}` });
  return { key: 'client', label: 'Client', value: match?.id ?? (name ? `new:${titleCase(name)}` : ''), options, required };
}

// ---------------------------------------------------------------- creating records on confirm

function ensureClient(store: Store, value: string): ID {
  if (!value.startsWith('new:')) return value;
  const name = value.slice(4);
  const existing = findClient(store.db, name);
  if (existing && similarity(existing.name, name) > 0.95) return existing.id;
  return store.create('clients', { name, email: '', phone: '', address: '', createdAt: today() }).id;
}

function ensureMember(store: Store, value: string): ID {
  if (!value.startsWith('new:')) return value;
  const name = value.slice(4);
  return store.create('team', {
    name, role: 'Crew', trade: 'General', initials: initialsOf(name), phone: '', email: '',
    hourlyRate: 30, weeklyCapacityHours: 40, active: true,
  }).id;
}

function ensureProject(store: Store, value: string, clientHint?: string, value$?: number): ID {
  if (!value.startsWith('new:')) return value;
  const name = value.slice(4);
  const clientName = titleCase(clientHint ?? ownerFromProjectName(name) ?? name);
  const clientId = ensureClient(store, findClient(store.db, clientName)?.id ?? `new:${clientName}`);
  const t = today();
  return store.create('projects', {
    name, clientId, address: '', type: guessType(name), stage: value$ ? 'Estimating' : 'Lead',
    startDate: t, endDate: addDays(t, 30), contractValue: value$ ?? 0, budget: Math.round((value$ ?? 0) * 0.72),
    progress: 0, managerId: store.db.team[0]?.id ?? '', createdAt: t,
  }).id;
}

// Pass the choice value ("new:Minh" or an existing id), not an id created moments ago:
// a record created during apply is not in store.db until React re-renders.
const nameOf = (db: DB, coll: 'projects' | 'team' | 'clients', value: string) =>
  value.startsWith('new:') ? value.slice(4) : (db[coll] as { id: string; name: string }[]).find((r) => r.id === value)?.name ?? '';

// ---------------------------------------------------------------- per-action steps

let seq = 0;
const sid = () => `step${++seq}`;

export const HELP =
  'I can log things for you. Try: “spent $250 on materials at Lowe’s for Belinda’s gate”, “Minh worked a full day today”, ' +
  '“new project Belinda’s gate, estimate $15,000”, “book Ravi on Mill Lane tomorrow 8–12”, “invoice Belinda’s gate $7,500 deposit”, ' +
  '“paid Minh 1400 for 7 days”, “ứng a Hai 500”, or ask “how much did we spend on Belinda’s gate?” / “how much do I owe Minh?”';

export function buildSteps(db: DB, actions: Action[], base = today()): Step[] {
  const cur = db.settings.currency;
  const money = (n: number) => fmtMoney(n, cur);
  const steps: Step[] = [];

  for (const a of actions) {
    switch (a.type) {
      case 'add_expense': {
        const amount = num(a.amount);
        const category = (EXPENSE_CATEGORIES as string[]).includes(String(a.category)) ? (a.category as ExpenseCategory) : 'Materials';
        const vendor = str(a.vendor) ?? '';
        const date = resolveDate(a.date, base);
        steps.push({
          id: sid(),
          title: `Add expense ${amount !== undefined ? money(amount) : ''}`.trim(),
          lines: [`${category}${vendor ? ` · ${vendor}` : ''}`, fmtDate(date, { weekday: 'short', day: 'numeric', month: 'short' })],
          choices: [projectChoice(db, str(a.project), true)],
          error: amount === undefined || amount <= 0 ? 'No amount found in the message.' : undefined,
          apply: (store, v) => {
            const projectId = ensureProject(store, v.project!);
            store.create('expenses', { projectId, category, vendor: vendor || category, amount: amount!, date, note: str(a.note) });
            return { text: `Added ${money(amount!)} ${category.toLowerCase()} to ${nameOf(store.db, 'projects', v.project!) || 'the project'}.`, link: `/projects/${projectId}?tab=costs` };
          },
        });
        break;
      }
      case 'log_time':
      case 'add_booking': {
        const isLog = a.type === 'log_time';
        const date = resolveDate(a.date ?? (isLog ? 'today' : 'tomorrow'), base);
        const worker = memberChoice(db, str(a.worker), 'worker', true);
        // Default project: what this worker is booked on that day, else what they last logged time on.
        const memberId = worker.value.startsWith('new:') ? '' : worker.value;
        const fallback =
          db.bookings.find((b) => b.memberId === memberId && b.date === date)?.projectId ??
          [...db.timeEntries].filter((t) => t.memberId === memberId).sort((x, y) => (x.date < y.date ? 1 : -1))[0]?.projectId;
        const project = projectChoice(db, str(a.project), true, fallback);
        const start = time(a.start) ?? db.settings.workdayStart;
        let hours = num(a.hours);
        let end = time(a.end);
        if (hours === undefined && end) hours = (timeToMinutes(end) - timeToMinutes(start)) / 60;
        if (hours === undefined) hours = isLog ? 8 : undefined;
        if (!end && hours !== undefined) end = minutesToTime(timeToMinutes(start) + hours * 60);
        if (!end) end = db.settings.workdayEnd;
        const h = hours ?? (timeToMinutes(end) - timeToMinutes(start)) / 60;
        steps.push({
          id: sid(),
          title: isLog ? `Log ${h}h for ${str(a.worker) ? titleCase(str(a.worker)!) : 'worker'}` : `Book ${str(a.worker) ? titleCase(str(a.worker)!) : 'crew'}`,
          lines: [fmtDate(date, { weekday: 'short', day: 'numeric', month: 'short' }), `${start}–${end}${isLog ? ' · added to timesheet and planner' : ' · on the planner'}`],
          choices: [worker, project],
          error: !(h > 0 && h <= 24) ? 'Could not work out the hours.' : undefined,
          apply: (store, v) => {
            const memberId = ensureMember(store, v.worker!);
            const projectId = ensureProject(store, v.project!);
            if (isLog) store.create('timeEntries', { memberId, projectId, date, hours: h, note: 'Logged by assistant' });
            const clash = store.db.bookings.some((b) => b.memberId === memberId && b.projectId === projectId && b.date === date && b.start < end! && start < b.end);
            if (!clash) {
              const kind: Booking['kind'] = 'Site work';
              store.create('bookings', { projectId, memberId, date, start, end: end!, title: str(a.title) ? titleCase(str(a.title)!) : nameOf(store.db, 'projects', v.project!) || 'Site work', kind });
            }
            const who = nameOf(store.db, 'team', v.worker!);
            return isLog
              ? { text: `Logged ${h}h for ${who} on ${fmtDate(date)}.`, link: `/planner?date=${date}` }
              : { text: `Booked ${who} ${fmtDate(date)} ${start}–${end}.`, link: `/planner?date=${date}` };
          },
        });
        break;
      }
      case 'create_project': {
        const name = str(a.name);
        const value = num(a.value);
        const existing = findProject(db, name);
        const client = clientChoice(db, str(a.client) ?? (name ? ownerFromProjectName(name) : undefined), true);
        steps.push({
          id: sid(),
          title: `New project${name ? `: ${name}` : ''}`,
          lines: [value ? `Contract value ${money(value)} · budget ${money(Math.round(value * 0.72))}` : 'No value given', existing ? `Similar project already exists: ${existing.name}` : 'Stage: ' + (value ? 'Estimating' : 'Lead')],
          choices: [client],
          error: !name ? 'No project name found.' : undefined,
          apply: (store, v) => {
            const clientId = ensureClient(store, v.client!);
            const t = today();
            const p = store.create('projects', {
              name: name!, clientId, address: store.db.clients.find((c) => c.id === clientId)?.address ?? '', type: guessType(name!),
              stage: value ? 'Estimating' : 'Lead', startDate: t, endDate: addDays(t, 30), contractValue: value ?? 0,
              budget: Math.round((value ?? 0) * 0.72), progress: 0, managerId: store.db.team[0]?.id ?? '', createdAt: t,
            });
            return { text: `Created project ${p.name}.`, link: `/projects/${p.id}` };
          },
        });
        break;
      }
      case 'create_client': {
        const name = str(a.name);
        const existing = findClient(db, name);
        steps.push({
          id: sid(),
          title: `New client${name ? `: ${titleCase(name)}` : ''}`,
          lines: [[str(a.phone), str(a.email), str(a.address)].filter(Boolean).join(' · ') || 'No contact details', ...(existing ? [`Similar client exists: ${existing.name}`] : [])],
          choices: [],
          error: !name ? 'No client name found.' : undefined,
          apply: (store) => {
            const c = store.create('clients', { name: titleCase(name!), phone: str(a.phone) ?? '', email: str(a.email) ?? '', address: str(a.address) ?? '', createdAt: today() });
            return { text: `Added client ${c.name}.`, link: `/clients/${c.id}` };
          },
        });
        break;
      }
      case 'create_task': {
        const title = str(a.title);
        const due = resolveDate(a.due ?? 'next_fri', base);
        steps.push({
          id: sid(),
          title: `New task${title ? `: ${title}` : ''}`,
          lines: [`Due ${fmtDate(due, { weekday: 'short', day: 'numeric', month: 'short' })}`],
          choices: [projectChoice(db, str(a.project), true), memberChoice(db, str(a.assignee), 'assignee', false)],
          error: !title ? 'No task found in the message.' : undefined,
          apply: (store, v) => {
            const projectId = ensureProject(store, v.project!);
            const assigneeId = v.assignee ? ensureMember(store, v.assignee) : undefined;
            store.create('tasks', { projectId, title: title!.charAt(0).toUpperCase() + title!.slice(1), assigneeId, dueDate: due, status: 'todo', priority: 'medium' });
            return { text: `Added task “${title}”.`, link: '/tasks' };
          },
        });
        break;
      }
      case 'create_estimate': {
        const amount = num(a.amount);
        const project = str(a.project);
        const clientName = str(a.client) ?? (project ? ownerFromProjectName(project) : undefined);
        const title = str(a.title) ?? project ?? 'Estimate';
        steps.push({
          id: sid(),
          title: `New estimate ${amount ? money(amount) : ''}`.trim(),
          lines: [title, 'Saved as a draft you can edit before sending'],
          choices: [clientChoice(db, clientName ?? db.clients.find((c) => c.id === findProject(db, project)?.clientId)?.name, true), projectChoice(db, project, false)],
          error: amount === undefined ? 'No amount found.' : undefined,
          apply: (store, v) => {
            const clientId = ensureClient(store, v.client!);
            const projectId = v.project ? ensureProject(store, v.project, nameOf(store.db, 'clients', v.client!)) : undefined;
            const t = today();
            const e = store.create('estimates', {
              number: nextNumber('EST', store.db.estimates.map((x) => x.number), 1001), clientId, projectId, title: titleCase(title),
              status: 'Draft', lineItems: [{ id: 'l1', description: titleCase(title), qty: 1, unit: 'lot', unitPrice: amount! }],
              taxRate: store.db.settings.defaultTaxRate, createdAt: t, validUntil: addDays(t, 30),
            });
            return { text: `Draft estimate ${e.number} created.`, link: `/estimates/${e.id}` };
          },
        });
        break;
      }
      case 'create_invoice': {
        const amount = num(a.amount);
        const note = str(a.note);
        steps.push({
          id: sid(),
          title: `New invoice ${amount ? money(amount) : ''}`.trim(),
          lines: [note ? titleCase(note) : 'Progress payment', 'Saved as a draft · due in 30 days'],
          choices: [projectChoice(db, str(a.project), true)],
          error: amount === undefined ? 'No amount found.' : undefined,
          apply: (store, v) => {
            const projectId = ensureProject(store, v.project!, str(a.client));
            const p = store.db.projects.find((x) => x.id === projectId);
            const t = today();
            const inv = store.create('invoices', {
              number: nextNumber('INV', store.db.invoices.map((x) => x.number), 2001), clientId: p?.clientId ?? '', projectId,
              status: 'Draft', lineItems: [{ id: 'l1', description: note ? titleCase(note) : 'Progress payment', qty: 1, unit: 'lot', unitPrice: amount! }],
              taxRate: 0, issueDate: t, dueDate: addDays(t, 30),
            });
            return { text: `Draft invoice ${inv.number} created.`, link: `/invoices/${inv.id}` };
          },
        });
        break;
      }
      case 'payment_received': {
        const amount = num(a.amount);
        const date = resolveDate(a.date, base);
        const client = findClient(db, str(a.client));
        let projectName = str(a.project);
        if (!projectName && client) projectName = db.projects.find((p) => p.clientId === client.id && p.stage !== 'Complete')?.name;
        const proj = findProject(db, projectName);
        const match = proj && amount !== undefined ? db.invoices.find((i) => i.projectId === proj.id && i.status !== 'Paid' && Math.abs(invoiceTotal(i) - amount) < 1) : undefined;
        steps.push({
          id: sid(),
          title: `Payment received ${amount ? money(amount) : ''}`.trim(),
          lines: [match ? `Marks invoice ${match.number} as paid` : 'No matching open invoice; records a paid invoice', fmtDate(date)],
          choices: [projectChoice(db, projectName, true)],
          error: amount === undefined ? 'No amount found.' : undefined,
          apply: (store, v) => {
            const projectId = ensureProject(store, v.project!, str(a.client));
            const inv = store.db.invoices.find((i) => i.projectId === projectId && i.status !== 'Paid' && Math.abs(invoiceTotal(i) - amount!) < 1);
            if (inv) {
              store.update('invoices', inv.id, { status: 'Paid', paidDate: date });
              return { text: `Invoice ${inv.number} marked paid.`, link: `/invoices/${inv.id}` };
            }
            const p = store.db.projects.find((x) => x.id === projectId);
            const created = store.create('invoices', {
              number: nextNumber('INV', store.db.invoices.map((x) => x.number), 2001), clientId: p?.clientId ?? '', projectId, status: 'Paid',
              lineItems: [{ id: 'l1', description: 'Payment received', qty: 1, unit: 'lot', unitPrice: amount! }], taxRate: 0,
              issueDate: date, dueDate: date, paidDate: date,
            });
            return { text: `Recorded ${money(amount!)} as paid (${created.number}).`, link: `/invoices/${created.id}` };
          },
        });
        break;
      }
      case 'set_stage':
      case 'set_progress': {
        const stage = PROJECT_STAGES.find((s) => s.toLowerCase() === String(a.stage ?? '').toLowerCase());
        const percent = num(a.percent);
        const isStage = a.type === 'set_stage';
        steps.push({
          id: sid(),
          title: isStage ? `Move project to ${stage ?? '?'}` : `Set progress to ${percent ?? '?'}%`,
          lines: [],
          choices: [projectChoice(db, str(a.project), true)],
          error: isStage ? (!stage ? 'Unknown stage.' : undefined) : percent === undefined || percent < 0 || percent > 100 ? 'Unknown percentage.' : undefined,
          apply: (store, v) => {
            if (v.project!.startsWith('new:')) throw new Error('Pick an existing project.');
            const patch: Partial<Project> = isStage ? { stage: stage as ProjectStage, ...(stage === 'Complete' ? { progress: 100 } : {}) } : { progress: Math.round(percent!) };
            store.update('projects', v.project!, patch);
            return { text: `${nameOf(store.db, 'projects', v.project!)} updated.`, link: `/projects/${v.project}` };
          },
        });
        break;
      }
      case 'pay_worker': {
        const worker = memberChoice(db, str(a.worker), 'worker', true);
        const member = db.team.find((m) => m.id === worker.value);
        const days = num(a.days);
        // "paid Minh for 3 days" with no amount: use his day rate.
        const amount = num(a.amount) ?? (days && member?.dayRate ? days * member.dayRate : undefined);
        const kind = String(a.kind ?? '').toLowerCase() === 'advance' ? 'Advance' : 'Wage';
        const date = resolveDate(a.date, base);
        const bal = member ? workerBalance(db, member.id) : undefined;
        steps.push({
          id: sid(),
          title: `${kind === 'Advance' ? 'Advance' : 'Pay'} ${str(a.worker) ? titleCase(str(a.worker)!) : 'worker'} ${amount !== undefined ? money(amount) : ''}`.trim(),
          lines: [
            `${kind === 'Advance' ? 'Advance against future pay' : 'Wages'}${days ? ` · ${days} day${days === 1 ? '' : 's'}` : ''} · ${fmtDate(date, { weekday: 'short', day: 'numeric', month: 'short' })}`,
            ...(bal && amount !== undefined ? [`Owed before: ${money(bal.owed)} → after: ${money(bal.owed - amount)}`] : []),
          ],
          choices: [worker],
          error: amount === undefined || amount <= 0 ? 'No amount found in the message.' : undefined,
          apply: (store, v) => {
            const memberId = ensureMember(store, v.worker!);
            store.create('workerPayments', { memberId, date, amount: amount!, kind, days, note: str(a.note) });
            return { text: `Recorded ${money(amount!)} ${kind === 'Advance' ? 'advance' : 'pay'} for ${nameOf(store.db, 'team', v.worker!)}.`, link: '/team' };
          },
        });
        break;
      }
      case 'query':
        steps.push({ id: sid(), title: '', lines: [], choices: [], answer: answerQuery(db, a, base) });
        break;
      default:
        steps.push({ id: sid(), title: '', lines: [], choices: [], answer: HELP });
    }
  }
  return steps;
}

// ---------------------------------------------------------------- questions

function periodRange(period: unknown, base: string): [string, string, string] {
  switch (period) {
    case 'today':
      return [base, base, 'today'];
    case 'last_week': {
      const s = addDays(startOfWeek(base), -7);
      return [s, addDays(s, 6), 'last week'];
    }
    case 'this_month':
      return [base.slice(0, 8) + '01', base, 'this month'];
    default:
      return [startOfWeek(base), addDays(startOfWeek(base), 6), 'this week'];
  }
}

export function answerQuery(db: DB, a: Action, base = today()): string {
  const money = (n: number) => fmtMoney(n, db.settings.currency);
  const topic = String(a.topic ?? '');
  if (topic === 'spent' || topic === 'summary') {
    const p = findProject(db, str(a.project));
    if (!p) return `I couldn’t find a project called “${str(a.project) ?? ''}”.`;
    const exp = db.expenses.filter((e) => e.projectId === p.id).reduce((s, e) => s + e.amount, 0);
    const entries = db.timeEntries.filter((t) => t.projectId === p.id);
    const hours = entries.reduce((s, t) => s + t.hours, 0);
    const labour = labourCost(db, entries);
    const spent = `${p.name}: ${money(exp + labour)} spent so far (${money(exp)} expenses + ${money(labour)} labour over ${hours}h).`;
    if (topic === 'spent') return spent;
    const invoiced = db.invoices.filter((i) => i.projectId === p.id && i.status !== 'Draft').reduce((s, i) => s + invoiceTotal(i), 0);
    return `${spent} Stage: ${p.stage}, ${p.progress}% done. Contract ${money(p.contractValue)}, invoiced ${money(invoiced)}, margin so far ${money(p.contractValue - exp - labour)}.`;
  }
  if (topic === 'hours') {
    const m = findMember(db, str(a.worker));
    if (!m) return `I couldn’t find “${str(a.worker) ?? ''}” on the team.`;
    const [from, to, label] = periodRange(a.period, base);
    const hours = db.timeEntries.filter((t) => t.memberId === m.id && t.date >= from && t.date <= to).reduce((s, t) => s + t.hours, 0);
    return `${m.name} logged ${hours}h ${label}.`;
  }
  if (topic === 'owed') {
    // "how much do I owe Minh" (one worker) or "what do I owe the crew" (everyone).
    const one = str(a.worker) ? findMember(db, str(a.worker)) : undefined;
    if (str(a.worker) && !one) return `I couldn’t find “${str(a.worker)}” on the team.`;
    const who = one ? [one] : db.team.filter((m) => m.active);
    const parts = who
      .map((m) => ({ m, b: workerBalance(db, m.id) }))
      .filter(({ b }) => one || b.owed !== 0)
      .map(({ m, b }) => `${m.name}: ${b.owed >= 0 ? `owed ${money(b.owed)}` : `advanced ${money(-b.owed)}`} (${b.days} days worked, paid ${money(b.paid)})`);
    return parts.length ? `${parts.join('; ')}.` : 'Nobody is owed anything — pay is up to date.';
  }
  if (topic === 'unpaid') {
    const open = db.invoices.filter((i) => isOpenInvoice(i) || invoiceStatus(i, base) === 'Overdue');
    if (!open.length) return 'Nothing outstanding — every sent invoice is paid.';
    const total = open.reduce((s, i) => s + invoiceTotal(i), 0);
    const lines = open.map((i) => `${i.number} ${db.clients.find((c) => c.id === i.clientId)?.name ?? ''} ${money(invoiceTotal(i))}${invoiceStatus(i, base) === 'Overdue' ? ' (overdue)' : ''}`);
    return `${money(total)} outstanding: ${lines.join('; ')}.`;
  }
  if (topic === 'schedule') {
    const [from, to, label] = periodRange(a.period ?? 'today', base);
    const list = db.bookings.filter((b) => b.date >= from && b.date <= to);
    if (!list.length) return `Nobody is booked ${label}.`;
    const byWho = new Map<string, number>();
    for (const b of list) byWho.set(b.memberId, (byWho.get(b.memberId) ?? 0) + 1);
    const names = [...byWho.keys()].map((id) => db.team.find((m) => m.id === id)?.name.split(' ')[0]).filter(Boolean);
    return `${list.length} bookings ${label}: ${names.join(', ')}.`;
  }
  return HELP;
}
