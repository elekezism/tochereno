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

export function norm(s: string | undefined | null): string {
  return String(s ?? '')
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
  // …and "<client> <last word>" ("Co Nhi Foundation" for Co Nhi's "Concrete Foundation").
  return best(name, db.projects, (p) => {
    const c = clientName(p.clientId);
    const last = p.name.trim().split(/\s+/).pop() ?? '';
    return [p.name, `${c.split(' ')[0]}s ${p.name}`, `${c} ${p.name}`, `${c} ${last}`, p.address ?? ''];
  }, 0.72, true);
}

export function findMember(db: DB, name?: string): TeamMember | undefined {
  if (!name) return undefined;
  return best(name, db.team, (m) => [m.name, m.name.split(' ')[0]!, m.initials], 0.8);
}

export function findClient(db: DB, name?: string): Client | undefined {
  if (!name) return undefined;
  return best(name, db.clients, (c) => [c.name, c.company ?? '', c.name.split(' ')[0]!], 0.8);
}

// ---------------------------------------------------------------- names must come from the message

const NAME_FIELDS = ['client', 'project', 'worker', 'assignee', 'name'] as const;
const STOP_AFTER = /^(the|cost|costs|price|giá|gia|contract|estimate|budget|total|value|for|is|was|on|at|\$|\d)/i;

/** Quoted bits of the message: "Concrete Foundation", “Co Nhi”. */
function quoted(message: string): string[] {
  return [...message.matchAll(/["“”']([^"“”']{2,60})["“”']/g)].map((m) => m[1]!.trim());
}

/** Words after "customer"/"client"/"khách"/"cho": the customer's name as written. */
function afterCustomerWord(message: string): string | undefined {
  const m = /\b(?:customer|client|khách|khach|cho)\s+(?:hàng\s+|hang\s+)?["“]?([^,.;:!?"“”\d$]+)/i.exec(message);
  if (!m) return undefined;
  const words: string[] = [];
  for (const w of m[1]!.trim().split(/\s+/)) {
    if (STOP_AFTER.test(w) || words.length === 3) break;
    words.push(w);
  }
  return words.length ? words.join(' ') : undefined;
}

/** The model sometimes "corrects" a name it doesn't know ("Co Nhi" → "Cinh"). A name that isn't
 *  in the message is replaced by the closest thing that is: a quoted name, the words after
 *  "customer …", or the best-matching run of words. */
export function groundActions(message: string, actions: Action[]): Action[] {
  const msg = norm(message.replace(/đ/gi, 'd'));
  const inMsg = (v: string) => {
    const n = norm(v.replace(/đ/gi, 'd'));
    return !!n && (` ${msg} `.includes(` ${n} `) || ` ${msg} `.includes(` ${n.replace(/s /g, ' ')} `) || msg.replace(/ /g, '').includes(n.replace(/ /g, '')));
  };
  const words = message.replace(/["“”]/g, ' ').split(/[\s,.;:!?]+/).filter(Boolean);
  const squash = (s: string) => norm(s.replace(/đ/gi, 'd')).replace(/ /g, '');
  /** "Chilan" from the model but "chị Lan" in the message: use the words as written. */
  const asWritten = (v: string) => {
    for (let i = 0; i < words.length; i++) for (let n = 2; n <= 4 && i + n <= words.length; n++) {
      const span = words.slice(i, i + n).join(' ');
      if (squash(span) === squash(v)) return span;
    }
    return undefined;
  };
  return actions.map((a) => {
    const used = new Set(NAME_FIELDS.map((f) => a[f]).filter((v): v is string => typeof v === 'string' && inMsg(v)).map((v) => norm(v)));
    const out: Action = { ...a };
    for (const f of NAME_FIELDS) {
      const v = a[f];
      if (typeof v !== 'string' || !v.trim()) continue;
      if (inMsg(v)) {
        const n = norm(v.replace(/đ/gi, 'd'));
        if (!` ${msg} `.includes(` ${n} `) && !v.includes(' ')) { const w = asWritten(v); if (w) out[f] = w; }
        continue;
      }
      const free = (c: string) => !used.has(norm(c));
      const q = quoted(message).filter(free);
      const spans: string[] = [];
      for (let i = 0; i < words.length; i++) for (let n = 1; n <= 3 && i + n <= words.length; n++) spans.push(words.slice(i, i + n).join(' '));
      let pick: string | undefined;
      if (f === 'client' && afterCustomerWord(message) && free(afterCustomerWord(message)!)) pick = afterCustomerWord(message);
      if (!pick && q.length === 1) pick = q[0];
      if (!pick) {
        const ranked = [...q, ...spans.filter(free)].map((c) => ({ c, s: similarity(v, c) })).sort((x, y) => y.s - x.s);
        if (ranked[0] && ranked[0].s >= 0.45) pick = ranked[0].c;
      }
      if (pick) { out[f] = pick; used.add(norm(pick)); }
    }
    return out;
  });
}

// ---------------------------------------------------------------- lists of expenses

const LIST_LINE = [
  /^\s*[-•*]?\s*\$?\s*(\d[\d,]*(?:\.\d+)?)\s*(k)?\s*(?:\$|usd|dollars?)?\s+(?:at\s+|for\s+|on\s+)?(.+?)\s*$/i, // "371.66 lowes"
  /^\s*[-•*]?\s*(.+?)\s*[:\-–]?\s+\$?\s*(\d[\d,]*(?:\.\d+)?)\s*(k)?\s*$/i, // "lowes 371.66" / "concrete: 2000"
];

function expenseKind(text: string): { vendor: string; category: ExpenseCategory } {
  const t = norm(text);
  const titled = text.replace(/\s+/g, ' ').trim().replace(/^\w/, (c) => c.toUpperCase());
  if (/\blowe?s?\b|\blowes\b/.test(t)) return { vendor: 'Lowe’s', category: 'Materials' };
  if (/home ?depot|\bhd\b/.test(t)) return { vendor: 'Home Depot', category: 'Materials' };
  if (/\bikea\b/.test(t)) return { vendor: 'IKEA', category: 'Materials' };
  if (/\brent|rental|thue\b/.test(t)) return { vendor: titled, category: 'Equipment' };
  if (/\b(gas|fuel|xang)\b/.test(t)) return { vendor: titled, category: 'Fuel' };
  if (/permit|giay phep/.test(t)) return { vendor: titled, category: 'Permits' };
  if (/\b(sub|subcontract\w*|labou?r|tho)\b/.test(t)) return { vendor: titled, category: 'Subcontractor' };
  return { vendor: titled, category: 'Materials' };
}

/** "Add those expenses to Co Nhi Foundation" followed by one "amount what" per line. The model
 *  can drop lines from a list, so when a message is a list the app reads every line itself and
 *  keeps only the project (and date) from the model. */
export function expandExpenseList(message: string, actions: Action[]): Action[] {
  const lines = message.split(/\r?\n/).map((l) => l.trim()).filter(Boolean);
  const items: { amount: number; text: string }[] = [];
  for (const line of lines.slice(1)) {
    for (const re of LIST_LINE) {
      const m = re.exec(line);
      if (!m) continue;
      const [amountStr, k, text] = re === LIST_LINE[0] ? [m[1]!, m[2], m[3]!] : [m[2]!, m[3], m[1]!];
      const amount = Number(amountStr.replace(/,/g, '')) * (k ? 1000 : 1);
      if (amount > 0 && /[a-z]/i.test(text)) { items.push({ amount, text }); break; }
    }
  }
  const expenses = actions.filter((a) => a.type === 'add_expense');
  if (items.length < 2 || (!expenses.length && !actions.every((a) => a.type === 'unknown'))) return actions;
  const header = lines[0]!;
  const fromHeader = /\b(?:to|for|on|vào|vao|cho)\s+(.+?)\s*[:.]?$/i.exec(header)?.[1];
  const project = str(expenses[0]?.project) ?? fromHeader;
  const date = expenses[0]?.date ?? 'today';
  const listed: Action[] = items.map(({ amount, text }) => ({ type: 'add_expense', project, amount, ...expenseKind(text), note: text, date }));
  return [...listed, ...actions.filter((a) => a.type !== 'add_expense' && a.type !== 'unknown')];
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
  '“paid Minh 1400 for 7 days”, “ứng a Hai 500”, or ask: “report current projects”, “how much does Belinda owe me?”, “how much do I owe Minh?”, ' +
  '“profit on Belinda’s gate”, “how much did we spend this month?”, “what came in this week?”, “open tasks”, “who’s working tomorrow?”, “Belinda’s phone”.';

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
    case 'tomorrow':
      return [addDays(base, 1), addDays(base, 1), 'tomorrow'];
    case 'last_week': {
      const s = addDays(startOfWeek(base), -7);
      return [s, addDays(s, 6), 'last week'];
    }
    case 'this_month':
      return [base.slice(0, 8) + '01', base, 'this month'];
    case 'last_month': {
      const first = parseISODate(base.slice(0, 8) + '01');
      first.setMonth(first.getMonth() - 1);
      const s = toISODate(first);
      return [s, addDays(base.slice(0, 8) + '01', -1), 'last month'];
    }
    case 'this_year':
      return [base.slice(0, 5) + '01-01', base, 'this year'];
    default:
      return [startOfWeek(base), addDays(startOfWeek(base), 6), 'this week'];
  }
}

/** Words that mean "all / the current jobs" rather than a project name. */
const GENERIC = /^(the |all |my |our |every |current |active |ongoing |open )*(current|active|ongoing|open|all|every|projects?|jobs?|cong trinh|công trình|du an|dự án|hien tai|hiện tại|everything|business|company)?( projects?| jobs?| now| hien tai| hiện tại)*$/i;
const isGeneric = (name?: string) => !name || GENERIC.test(name.trim());

type Found = { kind: 'project'; p: Project } | { kind: 'client'; c: Client } | { kind: 'member'; m: TeamMember };

/** Finds whatever a name refers to – a project, client or crew member – trying `prefer` first.
 *  The model sometimes puts a client's name in `worker` (or the reverse), so every field is tried. */
function resolveName(db: DB, name: string | undefined, prefer: Found['kind'][]): Found | undefined {
  if (!name) return undefined;
  for (const kind of prefer) {
    if (kind === 'project') { const p = findProject(db, name); if (p) return { kind, p }; }
    if (kind === 'client') { const c = findClient(db, name); if (c) return { kind, c }; }
    if (kind === 'member') { const m = findMember(db, name); if (m) return { kind, m }; }
  }
  return undefined;
}
const nameIn = (a: Action) => str(a.client) ?? str(a.project) ?? str(a.worker) ?? str(a.name);

const isActive = (p: Project) => p.stage !== 'Complete' && p.stage !== 'Lead';
const paidOn = (db: DB, projectId: ID) => db.invoices.filter((i) => i.projectId === projectId && i.status === 'Paid').reduce((s, i) => s + invoiceTotal(i), 0);

function projectNumbers(db: DB, p: Project) {
  const exp = db.expenses.filter((e) => e.projectId === p.id).reduce((s, e) => s + e.amount, 0);
  const entries = db.timeEntries.filter((t) => t.projectId === p.id);
  const hours = entries.reduce((s, t) => s + t.hours, 0);
  const labour = labourCost(db, entries);
  const paid = paidOn(db, p.id);
  return { exp, labour, hours, cost: exp + labour, paid, due: Math.max(0, p.contractValue - paid), profit: p.contractValue - exp - labour };
}

function projectReport(db: DB, p: Project, money: (n: number) => string): string {
  const n = projectNumbers(db, p);
  const tasks = db.tasks.filter((t) => t.projectId === p.id && t.status !== 'done').length;
  return `${p.name} – ${p.stage}, ${p.progress}% done. Spent ${money(n.cost)} (${money(n.exp)} expenses + ${money(n.labour)} labour, ${n.hours}h)` +
    `${p.budget ? ` of ${money(p.budget)} budget` : ''}. Contract ${money(p.contractValue)}, client paid ${money(n.paid)}, still to collect ${money(n.due)}. ` +
    `Profit so far ${money(n.profit)}.${tasks ? ` ${tasks} open task${tasks === 1 ? '' : 's'}.` : ''}`;
}

function projectsOverview(db: DB, money: (n: number) => string, list = db.projects.filter(isActive)): string {
  if (!list.length) return 'No active projects right now.';
  const rows = list.map((p) => {
    const n = projectNumbers(db, p);
    return `• ${p.name} – ${p.stage} ${p.progress}%, spent ${money(n.cost)}, collected ${money(n.paid)} of ${money(p.contractValue)}`;
  });
  const due = list.reduce((s, p) => s + projectNumbers(db, p).due, 0);
  return `${list.length} active project${list.length === 1 ? '' : 's'}:\n${rows.join('\n')}\nStill to collect: ${money(due)}.`;
}

function clientBalance(db: DB, c: Client, money: (n: number) => string): string {
  const projects = db.projects.filter((p) => p.clientId === c.id && p.stage !== 'Lead');
  if (!projects.length) return `${c.name} has no projects yet, so nothing is owed.`;
  const parts = projects.map((p) => {
    const n = projectNumbers(db, p);
    return `${p.name}: paid ${money(n.paid)} of ${money(p.contractValue)}, ${money(n.due)} left`;
  });
  const due = projects.reduce((s, p) => s + projectNumbers(db, p).due, 0);
  const open = db.invoices.filter((i) => i.clientId === c.id && i.status !== 'Paid' && i.status !== 'Draft');
  const inv = open.length ? ` Open invoices: ${open.map((i) => `${i.number} ${money(invoiceTotal(i))}`).join(', ')}.` : '';
  return `${c.name} still owes ${money(due)}. ${parts.join('; ')}.${inv}`;
}

function workerOwed(db: DB, m: TeamMember, money: (n: number) => string): string {
  const b = workerBalance(db, m.id);
  return `${m.name}: ${b.owed >= 0 ? `owed ${money(b.owed)}` : `advanced ${money(-b.owed)}`} (${b.days} days worked, earned ${money(b.earned)}, paid ${money(b.paid)}).`;
}

const notFound = (name: string) => `I couldn’t find “${name}” in your projects, clients or team. Check the spelling, or ask “report current projects” for everything.`;

export function answerQuery(db: DB, a: Action, base = today()): string {
  const money = (n: number) => fmtMoney(n, db.settings.currency);
  const topic = String(a.topic ?? '');
  const name = nameIn(a);
  const [from, to, label] = periodRange(a.period, base);
  const inPeriod = (d?: string) => !!d && d >= from && d <= to;

  if (topic === 'projects') return projectsOverview(db, money);

  if (topic === 'spent' || topic === 'summary' || topic === 'profit') {
    if (isGeneric(name)) {
      if (topic === 'spent' && a.period) {
        const exp = db.expenses.filter((e) => inPeriod(e.date)).reduce((s, e) => s + e.amount, 0);
        const labour = labourCost(db, db.timeEntries.filter((t) => inPeriod(t.date)));
        return `Spent ${money(exp + labour)} ${label} (${money(exp)} expenses + ${money(labour)} labour).`;
      }
      return projectsOverview(db, money);
    }
    const f = resolveName(db, name, ['project', 'client', 'member']);
    if (!f) return notFound(name!);
    if (f.kind === 'client') {
      const list = db.projects.filter((p) => p.clientId === f.c.id);
      return list.length ? list.map((p) => projectReport(db, p, money)).join('\n') : `${f.c.name} has no projects yet.`;
    }
    if (f.kind === 'member') return workerOwed(db, f.m, money);
    const n = projectNumbers(db, f.p);
    if (topic === 'spent') return `${f.p.name}: ${money(n.cost)} spent so far (${money(n.exp)} expenses + ${money(n.labour)} labour over ${n.hours}h).`;
    if (topic === 'profit') return `${f.p.name}: contract ${money(f.p.contractValue)} − costs ${money(n.cost)} = ${money(n.profit)} profit so far.`;
    return projectReport(db, f.p, money);
  }

  if (topic === 'balance' || topic === 'owed') {
    // "how much does Belinda owe me" (client) or "how much do I owe Minh" (crew) – decided by who the name is.
    if (!name) {
      if (topic === 'balance') return answerQuery(db, { ...a, topic: 'unpaid' }, base);
      const rows = db.team.filter((m) => m.active && workerBalance(db, m.id).owed !== 0).map((m) => workerOwed(db, m, money));
      return rows.length ? rows.join('\n') : 'Nobody is owed anything — pay is up to date.';
    }
    const f = resolveName(db, name, topic === 'owed' ? ['member', 'client', 'project'] : ['client', 'project', 'member']);
    if (!f) return notFound(name);
    if (f.kind === 'member') return workerOwed(db, f.m, money);
    if (f.kind === 'client') return clientBalance(db, f.c, money);
    const n = projectNumbers(db, f.p);
    return `${f.p.name}: client paid ${money(n.paid)} of ${money(f.p.contractValue)}, ${money(n.due)} still to collect.`;
  }

  if (topic === 'hours') {
    const f = resolveName(db, name, ['member', 'project']);
    if (!f && name) return notFound(name);
    const entries = db.timeEntries.filter((t) => inPeriod(t.date));
    if (!f) {
      const total = entries.reduce((s, t) => s + t.hours, 0);
      return `The crew logged ${total}h ${label}.`;
    }
    if (f.kind === 'project') return `${f.p.name}: ${entries.filter((t) => t.projectId === f.p.id).reduce((s, t) => s + t.hours, 0)}h logged ${label}.`;
    if (f.kind === 'client') return notFound(name!);
    const mine = entries.filter((t) => t.memberId === f.m.id);
    const hours = mine.reduce((s, t) => s + t.hours, 0);
    return `${f.m.name} logged ${hours}h ${label}${f.m.dayRate ? ` (${Math.round((hours / 8) * 10) / 10} days)` : ''}.`;
  }

  if (topic === 'income') {
    const paid = db.invoices.filter((i) => i.status === 'Paid' && inPeriod(i.paidDate));
    const total = paid.reduce((s, i) => s + invoiceTotal(i), 0);
    return paid.length ? `${money(total)} came in ${label} from ${paid.length} payment${paid.length === 1 ? '' : 's'}.` : `No payments recorded ${label}.`;
  }

  if (topic === 'tasks') {
    const f = resolveName(db, name, ['project', 'member', 'client']);
    let open = db.tasks.filter((t) => t.status !== 'done');
    if (f?.kind === 'project') open = open.filter((t) => t.projectId === f.p.id);
    if (f?.kind === 'member') open = open.filter((t) => t.assigneeId === f.m.id);
    if (f?.kind === 'client') open = open.filter((t) => db.projects.find((p) => p.id === t.projectId)?.clientId === f.c.id);
    if (!open.length) return 'No open tasks.';
    open.sort((x, y) => x.dueDate.localeCompare(y.dueDate));
    const rows = open.slice(0, 10).map((t) => `• ${t.title} – ${db.projects.find((p) => p.id === t.projectId)?.name ?? ''}, due ${fmtDate(t.dueDate, { day: 'numeric', month: 'short' })}`);
    return `${open.length} open task${open.length === 1 ? '' : 's'}:\n${rows.join('\n')}${open.length > 10 ? '\n…' : ''}`;
  }

  if (topic === 'contact') {
    const f = resolveName(db, name, ['client', 'member', 'project']);
    if (!f) return name ? notFound(name) : HELP;
    if (f.kind === 'member') return `${f.m.name}: ${[f.m.phone, f.m.email].filter(Boolean).join(' · ') || 'no phone or email saved'}.`;
    const c = f.kind === 'client' ? f.c : db.clients.find((x) => x.id === f.p.clientId);
    if (!c) return notFound(name!);
    return `${c.name}: ${[c.phone, c.email, c.address].filter(Boolean).join(' · ') || 'no contact details saved'}.`;
  }

  if (topic === 'unpaid') {
    const open = db.invoices.filter((i) => isOpenInvoice(i) || invoiceStatus(i, base) === 'Overdue');
    const due = db.projects.filter(isActive).reduce((s, p) => s + projectNumbers(db, p).due, 0);
    const tail = due ? ` Across active projects ${money(due)} of contract value is still to collect.` : '';
    if (!open.length) return `No open invoices.${tail}`;
    const total = open.reduce((s, i) => s + invoiceTotal(i), 0);
    const lines = open.map((i) => `${i.number} ${db.clients.find((c) => c.id === i.clientId)?.name ?? ''} ${money(invoiceTotal(i))}${invoiceStatus(i, base) === 'Overdue' ? ' (overdue)' : ''}`);
    return `${money(total)} in open invoices: ${lines.join('; ')}.${tail}`;
  }

  if (topic === 'schedule') {
    const [sFrom, sTo, sLabel] = periodRange(a.period ?? 'today', base);
    const f = resolveName(db, name, ['member', 'project']);
    let list = db.bookings.filter((b) => b.date >= sFrom && b.date <= sTo);
    if (f?.kind === 'member') list = list.filter((b) => b.memberId === f.m.id);
    if (f?.kind === 'project') list = list.filter((b) => b.projectId === f.p.id);
    if (!list.length) return `Nothing booked ${sLabel}.`;
    list.sort((x, y) => (x.date + x.start).localeCompare(y.date + y.start));
    const rows = list.slice(0, 12).map((b) => `• ${fmtDate(b.date, { weekday: 'short' })} ${b.start}–${b.end} ${db.team.find((m) => m.id === b.memberId)?.name.split(' ')[0] ?? ''} @ ${db.projects.find((p) => p.id === b.projectId)?.name ?? b.title}`);
    return `${list.length} booking${list.length === 1 ? '' : 's'} ${sLabel}:\n${rows.join('\n')}`;
  }
  return HELP;
}
