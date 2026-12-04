// How TOCHE Ops data is laid out in the Google Sheet, and back.
//
// One tab per collection (team, clients, projects, ...). Row 1 holds the field names, each
// following row is one record. Lists and objects (an invoice's line items) are stored as JSON
// in a column whose header ends in " (json)". A "settings" tab holds one setting per row, and
// a "_meta" tab holds the sync revision. Editing values in the sheet by hand is fine; keep the
// "id" column and the header row as they are.

import type { Collection, DB, Settings } from '../data/types';
import { withDefaults } from '../data/store';
import { withRequired } from '../data/required';

export const COLLECTIONS: Collection[] = [
  'team', 'clients', 'projects', 'bookings', 'tasks', 'estimates', 'invoices',
  'expenses', 'timeEntries', 'workerPayments', 'documents',
];
export const SETTINGS_TAB = 'settings';
export const META_TAB = '_meta';
export const ALL_TABS = [...COLLECTIONS, SETTINGS_TAB, META_TAB];

/** Google Sheets refuses cells over 50,000 characters; uploaded files stay in the browser. */
export const MAX_CELL = 45000;
const JSON_SUFFIX = ' (json)';

export type Cell = string | number | boolean;
export type Grid = Cell[][];
export type Tabs = Record<string, Grid>;

export const emptyDb = (settings: Settings): DB => ({
  version: 1, settings, team: [], clients: [], projects: [], bookings: [], tasks: [], estimates: [],
  invoices: [], expenses: [], timeEntries: [], workerPayments: [], documents: [],
});

function toCell(v: unknown): Cell {
  if (v === undefined || v === null) return '';
  if (typeof v === 'number' || typeof v === 'boolean') return v;
  if (typeof v === 'string') return v;
  return JSON.stringify(v);
}

/** Record list → header row + one row per record. */
export function rowsOf(records: Record<string, unknown>[]): Grid {
  const keys: string[] = ['id'];
  const json = new Set<string>();
  for (const r of records) {
    for (const [k, v] of Object.entries(r)) {
      if (k === 'dataUrl' && typeof v === 'string' && v.length > MAX_CELL) continue;
      if (!keys.includes(k)) keys.push(k);
      if (v !== null && typeof v === 'object') json.add(k);
    }
  }
  const header = keys.map((k) => (json.has(k) ? k + JSON_SUFFIX : k));
  const rows = records.map((r) =>
    keys.map((k) => {
      const v = r[k];
      if (k === 'dataUrl' && typeof v === 'string' && v.length > MAX_CELL) return '';
      return json.has(k) ? (v === undefined ? '' : JSON.stringify(v)) : toCell(v);
    }),
  );
  return [header, ...rows];
}

export function dbToTabs(db: DB, rev: number, device = '', writeId = ''): Tabs {
  const tabs: Tabs = {};
  for (const c of COLLECTIONS) tabs[c] = rowsOf(db[c] as unknown as Record<string, unknown>[]);
  tabs[SETTINGS_TAB] = [['setting', 'value'], ...Object.entries(db.settings).map(([k, v]) => [k, toCell(v)])];
  tabs[META_TAB] = [
    ['key', 'value'],
    ['rev', rev],
    ['updatedAt', new Date().toISOString()],
    ['updatedBy', device],
    ['writeId', writeId],
    ['note', 'TOCHE Ops data. Edit values freely; keep the id column and header rows.'],
  ];
  return tabs;
}

/** A date typed by hand into the sheet comes back as a serial number. */
function serialToIso(n: number): string {
  const ms = Math.round((n - 25569) * 86400000);
  return new Date(ms).toISOString().slice(0, 10);
}
const DATE_FIELD = /(date|At)$/i;

function fromCell(field: string, v: Cell | undefined): unknown {
  if (v === undefined || v === '') return undefined;
  if (typeof v === 'number' && DATE_FIELD.test(field) && v > 20000 && v < 80000) return serialToIso(v);
  return v;
}

/** Header row + rows → record list. Rows without an id are skipped. */
export function recordsOf(grid: Grid | undefined): Record<string, unknown>[] {
  if (!grid || !grid.length) return [];
  const header = grid[0]!.map((h) => String(h ?? '').trim());
  const out: Record<string, unknown>[] = [];
  for (const row of grid.slice(1)) {
    const rec: Record<string, unknown> = {};
    header.forEach((h, i) => {
      if (!h) return;
      const isJson = h.endsWith(JSON_SUFFIX);
      const key = isJson ? h.slice(0, -JSON_SUFFIX.length) : h;
      const cell = row[i];
      if (isJson) {
        if (cell === undefined || cell === '') return;
        try { rec[key] = JSON.parse(String(cell)); } catch { /* leave out a broken hand edit */ }
        return;
      }
      const v = fromCell(key, cell);
      if (v !== undefined) rec[key] = key === 'id' ? String(v) : v;
    });
    if (rec.id) out.push(rec);
  }
  return out;
}

/** Reads the tabs back into a DB. `local` supplies what the sheet can't hold (big uploaded files). */
export function tabsToDb(tabs: Tabs, local: DB): DB {
  const db = emptyDb({ ...local.settings }) as unknown as Record<string, unknown>;
  for (const c of COLLECTIONS) db[c] = recordsOf(tabs[c]).map((r) => withRequired(c, r));
  const settings: Record<string, unknown> = { ...local.settings };
  for (const row of (tabs[SETTINGS_TAB] ?? []).slice(1)) {
    const k = String(row[0] ?? '').trim();
    if (k) settings[k] = row[1] === '' || row[1] === undefined ? undefined : row[1];
  }
  db.settings = settings;
  const out = withDefaults(db as unknown as DB);
  const files = new Map(local.documents.filter((d) => d.dataUrl).map((d) => [d.id, d.dataUrl]));
  out.documents = out.documents.map((d) => (d.dataUrl || !files.has(d.id) ? d : { ...d, dataUrl: files.get(d.id) }));
  return out;
}

export function revOf(meta: Grid | undefined): number {
  const row = (meta ?? []).find((r) => r[0] === 'rev');
  const n = Number(row?.[1]);
  return Number.isFinite(n) ? n : 0;
}

/** Identifies one particular save: revision number + a random id written with it. */
export function stampOf(meta: Grid | undefined): string {
  const id = (meta ?? []).find((r) => r[0] === 'writeId')?.[1] ?? '';
  return `${revOf(meta)}:${id}`;
}

/** Stable text of a DB for "did anything change" checks (uploaded files left out). */
export function fingerprint(db: unknown): string {
  // Keys sorted, so the same data always gives the same text whatever order its fields are in.
  return JSON.stringify(db, (k, v) => {
    if (k === 'dataUrl') return undefined;
    if (v && typeof v === 'object' && !Array.isArray(v)) return Object.fromEntries(Object.keys(v).sort().map((x) => [x, (v as Record<string, unknown>)[x]]));
    return v;
  });
}

/** The built-in sample business (Marco, Mill Lane …), not real data. */
export const isSample = (db: DB) => db.team.some((m) => m.id === 'tm_marco') && db.projects.some((p) => p.id === 'pr_mill');
export const recordCount = (db: DB) => COLLECTIONS.reduce((n, c) => n + db[c].length, 0);
