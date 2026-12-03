import { expect, test } from 'vitest';
import { createSeed } from '../data/seed';
import type { DB } from '../data/types';
import { SyncEngine, type FirstChoice, type KV, type Status } from './engine';
import type { SheetApi, SheetRef } from './google';
import { mergeDb } from './merge';
import { dbToTabs, emptyDb, fingerprint, META_TAB, recordsOf, stampOf, tabsToDb, type Tabs } from './sheetFormat';

const clone = <T,>(x: T): T => JSON.parse(JSON.stringify(x)) as T;

/** The business's own data: the sample with its ids renamed so it doesn't count as "sample". */
function realDb(): DB {
  const s = createSeed();
  const text = JSON.stringify(s).replaceAll('tm_marco', 'tm_owner').replaceAll('pr_mill', 'pr_gate');
  return JSON.parse(text) as DB;
}

/** One Google Sheet in memory, behaving like the real API (atomic writes, stamps). */
class FakeSheet implements SheetApi {
  tabs: Tabs | null = null;
  writes = 0;
  beforeVerify: (() => void) | null = null; // runs between a write and the next stamp read
  private pending = false;
  async find(): Promise<SheetRef | null> { return this.tabs ? { id: 's1', url: 'u', name: 'TOCHE Ops data' } : null; }
  async create(title: string) { this.tabs = {}; return { id: 's1', url: 'u', name: title }; }
  async readStamp() {
    if (this.pending && this.beforeVerify) { const f = this.beforeVerify; this.beforeVerify = null; f(); }
    this.pending = false;
    return stampOf(this.tabs?.[META_TAB]);
  }
  async readTabs() { return clone(this.tabs ?? {}); }
  async writeTabs(_id: string, tabs: Tabs) { this.tabs = clone(tabs); this.writes++; this.pending = true; }
}

class MemKV implements KV {
  m = new Map<string, string>();
  getItem(k: string) { return this.m.get(k) ?? null; }
  setItem(k: string, v: string) { this.m.set(k, v); }
  removeItem(k: string) { this.m.delete(k); }
}

/** A browser: its own data, its own sync memory, connected to the shared sheet. */
function device(sheet: FakeSheet, start: DB, choice: FirstChoice | null = 'use-sheet') {
  const d = {
    db: clone(start),
    statuses: [] as Status[],
    backups: 0,
    asked: 0,
    engine: null as unknown as SyncEngine,
  };
  d.engine = new SyncEngine(sheet, {
    getLocal: () => d.db,
    setLocal: (db) => { d.db = db; },
    choose: async () => { d.asked++; return choice; },
    backup: () => { d.backups++; },
    onStatus: (s) => { d.statuses.push(s); },
    device: 'test',
  }, 0, new MemKV());
  return d;
}

test('data survives the trip to the sheet and back', () => {
  const db = realDb();
  db.team[0]!.dayRate = 200;
  db.tasks[0]!.assigneeId = undefined;
  const back = tabsToDb(dbToTabs(db, 3, 'pc', 'abc'), db);
  expect(fingerprint(back)).toBe(fingerprint(db));
  expect(back.invoices[0]!.lineItems.length).toBeGreaterThan(0); // stored as JSON
  expect(stampOf(dbToTabs(db, 3, 'pc', 'abc')[META_TAB])).toBe('3:abc');
});

test('hand edits in the sheet are read sensibly', () => {
  const recs = recordsOf([
    ['id', 'date', 'amount', 'note', 'lineItems (json)'],
    ['e1', 46359, 120, '', '[{"id":"l1"}]'], // a date typed into the sheet comes back as a serial number
    ['', '2026-12-01', 5, 'no id → skipped', ''],
    ['e2', '2026-12-02', '', 'x', 'not json'],
  ]);
  expect(recs).toEqual([
    { id: 'e1', date: '2026-12-03', amount: 120, lineItems: [{ id: 'l1' }] },
    { id: 'e2', date: '2026-12-02', note: 'x' },
  ]);
});

test('big uploaded files stay in the browser but are not lost', () => {
  const db = realDb();
  db.documents[0]!.dataUrl = 'data:application/pdf;base64,' + 'A'.repeat(60000);
  const tabs = dbToTabs(db, 1);
  expect(JSON.stringify(tabs).length).toBeLessThan(60000);
  const back = tabsToDb(tabs, db);
  expect(back.documents[0]!.dataUrl).toBe(db.documents[0]!.dataUrl);
});

test('merge: one-sided edits, deletes and conflicts', () => {
  const base = realDb();
  const local = clone(base);
  const remote = clone(base);
  local.clients[0]!.phone = 'local';                 // only here
  remote.clients[1]!.phone = 'remote';               // only there
  remote.expenses = remote.expenses.slice(1);        // deleted there
  local.team[1]!.hourlyRate = 1;                     // both edited → this device wins
  remote.team[1]!.hourlyRate = 2;
  local.tasks = local.tasks.filter((t) => t.id !== base.tasks[0]!.id); // deleted here, edited there → stays deleted
  remote.tasks[0]!.title = 'edited';
  const { db, conflicts } = mergeDb(base, local, remote);
  expect(db.clients[0]!.phone).toBe('local');
  expect(db.clients[1]!.phone).toBe('remote');
  expect(db.expenses.length).toBe(base.expenses.length - 1);
  expect(db.team[1]!.hourlyRate).toBe(1);
  expect(db.tasks.find((t) => t.id === base.tasks[0]!.id)).toBeUndefined();
  expect(conflicts).toBe(2);
});

test('first device creates the sheet; a second browser with sample data takes the real data', async () => {
  const sheet = new FakeSheet();
  const office = device(sheet, realDb());
  expect(await office.engine.connect()).toBe('created');
  const phone = device(sheet, createSeed()); // a fresh browser shows the sample business
  expect(await phone.engine.connect()).toBe('joined');
  expect(phone.asked).toBe(0);
  expect(fingerprint(phone.db)).toBe(fingerprint(office.db));
  expect(phone.backups).toBe(1);
});

test('the sample business is not uploaded to a new sheet', async () => {
  const sheet = new FakeSheet();
  const d = device(sheet, createSeed());
  await d.engine.connect();
  expect(d.db.projects).toEqual([]);
  expect(tabsToDb(sheet.tabs!, d.db).projects).toEqual([]);
});

test('changes on two devices reach each other, both kept', async () => {
  const sheet = new FakeSheet();
  const a = device(sheet, realDb());
  await a.engine.connect();
  const b = device(sheet, emptyDb(realDb().settings));
  await b.engine.connect();

  a.db = { ...a.db, clients: a.db.clients.map((c, i) => (i === 0 ? { ...c, phone: 'from A' } : c)) };
  b.db = { ...b.db, clients: b.db.clients.map((c, i) => (i === 1 ? { ...c, phone: 'from B' } : c)) };
  await a.engine.sync();
  await b.engine.sync(); // pulls A's change, merges its own, uploads
  await a.engine.sync(); // pulls B's
  for (const d of [a, b]) {
    expect(d.db.clients[0]!.phone).toBe('from A');
    expect(d.db.clients[1]!.phone).toBe('from B');
  }
  expect(fingerprint(a.db)).toBe(fingerprint(b.db));
  const writes = sheet.writes;
  await a.engine.sync(); // nothing changed → nothing written
  expect(sheet.writes).toBe(writes);
});

test('two devices saving at the same moment: neither change is lost', async () => {
  const sheet = new FakeSheet();
  const a = device(sheet, realDb());
  await a.engine.connect();
  const b = device(sheet, emptyDb(realDb().settings));
  await b.engine.connect();

  a.db = { ...a.db, clients: a.db.clients.map((c, i) => (i === 0 ? { ...c, phone: 'A' } : c)) };
  b.db = { ...b.db, clients: b.db.clients.map((c, i) => (i === 1 ? { ...c, phone: 'B' } : c)) };
  // B's upload lands right after A's, before A checks: B (still on the old revision) overwrites A.
  sheet.beforeVerify = () => { sheet.tabs = dbToTabs(b.db, Number(stampOf(sheet.tabs![META_TAB]).split(':')[0]), 'b', 'b-wins'); };
  await a.engine.sync();
  await b.engine.sync();
  await a.engine.sync();
  for (const d of [a, b]) {
    expect(d.db.clients[0]!.phone).toBe('A');
    expect(d.db.clients[1]!.phone).toBe('B');
  }
});

test('different real data on both sides: the person chooses (merge keeps both)', async () => {
  const sheet = new FakeSheet();
  const a = device(sheet, realDb());
  await a.engine.connect();
  const other = realDb();
  other.clients = [{ ...other.clients[0]!, id: 'cl_new', name: 'Vy' }];
  other.projects = []; other.invoices = []; other.estimates = []; other.bookings = []; other.tasks = [];
  other.expenses = []; other.timeEntries = []; other.documents = [];
  const b = device(sheet, other, 'merge');
  await b.engine.connect();
  expect(b.asked).toBe(1);
  expect(b.db.clients.some((c) => c.name === 'Vy')).toBe(true);
  expect(b.db.clients.length).toBe(realDb().clients.length + 1);
  const c = device(sheet, other, null); // cancel
  expect(await c.engine.connect()).toBe('cancelled');
  expect(c.engine.connected).toBe(false);
});
