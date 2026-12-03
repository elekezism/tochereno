// Keeps this browser's data and the Google Sheet in step.
//
// Every device keeps working from its own copy (so the app is fast and works offline) and
// remembers the last version it agreed on with the sheet ("base") and the stamp of the sheet's
// last save (revision + random write id). A sync reads the sheet's stamp:
//  - unchanged → upload this device's changes, if any;
//  - changed   → download the sheet, merge record by record with this device (merge.ts), upload.
// Sheets has no "write only if unchanged", so after each upload the stamp is read again a moment
// later; if another device saved over us in that moment, our changes are merged in again.

import type { DB } from '../data/types';
import { AuthNeeded, Offline, type SheetApi, type SheetRef } from './google';
import { mergeDb } from './merge';
import { dbToTabs, emptyDb, fingerprint, isSample, recordCount, stampOf, tabsToDb, META_TAB } from './sheetFormat';

export const STATE_KEY = 'toche-ops.sync.v1';
export const BASE_KEY = 'toche-ops.sync.base.v1';
export const SHEET_TITLE = 'TOCHE Ops data';

export interface SyncState { sheet: SheetRef; stamp: string }
export type Status = 'off' | 'syncing' | 'synced' | 'signin' | 'offline' | 'error';

/** What to do when this browser and an existing sheet both hold different data. */
export type FirstChoice = 'use-sheet' | 'merge' | 'use-browser';

export interface Host {
  getLocal(): DB;
  setLocal(db: DB): void;
  /** Data found on both sides at first connect: ask the person. null = cancel. */
  choose(info: { sheetRecords: number; browserRecords: number; sheet: SheetRef }): Promise<FirstChoice | null>;
  /** This browser's data is about to be replaced: keep a copy. */
  backup(db: DB): void;
  onStatus(s: Status, detail?: string): void;
  device: string;
}

/** Where sync state is kept: this browser's localStorage (a separate one per device in tests). */
export type KV = Pick<Storage, 'getItem' | 'setItem' | 'removeItem'>;
const newId = () => Math.random().toString(36).slice(2, 10);
const revIn = (stamp: string) => Number(stamp.split(':')[0]) || 0;

export class SyncEngine {
  state: SyncState | null;
  private base: DB | null;
  private running: Promise<void> | null = null;
  private again = false;

  constructor(private api: SheetApi, private host: Host, private verifyDelayMs = 1500, private kv: KV = localStorage) {
    this.state = this.read<SyncState>(STATE_KEY);
    this.base = this.read<DB>(BASE_KEY);
  }

  private read<T>(k: string): T | null { try { const v = this.kv.getItem(k); return v ? (JSON.parse(v) as T) : null; } catch { return null; } }
  private write(k: string, v: unknown) { try { this.kv.setItem(k, JSON.stringify(v)); } catch { /* storage full: next sync retries */ } }

  get connected() { return !!this.state; }

  private commit(db: DB, stamp: string) {
    this.base = db;
    this.state = { ...this.state!, stamp };
    this.write(BASE_KEY, db);
    this.write(STATE_KEY, this.state);
  }

  /** Uploads `db` as the next revision and checks nobody saved over it. */
  private async push(db: DB, prevStamp: string, prevBase: DB | null) {
    const writeId = newId();
    const rev = revIn(prevStamp) + 1;
    await this.api.writeTabs(this.state!.sheet.id, dbToTabs(db, rev, this.host.device, writeId));
    const stamp = `${rev}:${writeId}`;
    this.commit(db, stamp);
    if (this.verifyDelayMs) await new Promise((r) => setTimeout(r, this.verifyDelayMs));
    const now = await this.api.readStamp(this.state!.sheet.id);
    if (now !== stamp) {
      // Another device saved at the same moment and replaced our upload. Forget that we
      // uploaded, so the next round merges this device's changes into theirs again.
      this.base = prevBase;
      this.state = { ...this.state!, stamp: prevStamp };
      this.write(BASE_KEY, prevBase);
      this.write(STATE_KEY, this.state);
      this.again = true;
    }
  }

  /** First connect on this device (call from a click, after signing in). */
  async connect(): Promise<'created' | 'joined' | 'cancelled'> {
    this.host.onStatus('syncing');
    const local = this.host.getLocal();
    const found = await this.api.find();
    if (!found) {
      const sheet = await this.api.create(SHEET_TITLE);
      // The built-in sample business is not uploaded: the sheet starts empty instead.
      const start = isSample(local) ? emptyDb(local.settings) : local;
      if (start !== local) { this.host.backup(local); this.host.setLocal(start); }
      this.state = { sheet, stamp: '0:' };
      await this.push(start, '0:', null);
      this.host.onStatus('synced');
      return 'created';
    }
    const tabs = await this.api.readTabs(found.id);
    const remote = tabsToDb(tabs, local);
    const stamp = stampOf(tabs[META_TAB]);
    const localReal = recordCount(local) > 0 && !isSample(local);
    let choice: FirstChoice = 'use-sheet';
    if (localReal && recordCount(remote) === 0) choice = 'use-browser';
    else if (localReal && fingerprint(local) !== fingerprint(remote)) {
      const picked = await this.host.choose({ sheetRecords: recordCount(remote), browserRecords: recordCount(local), sheet: found });
      if (!picked) { this.host.onStatus('off'); return 'cancelled'; }
      choice = picked;
    }
    const result =
      choice === 'use-sheet' ? remote
        : choice === 'use-browser' ? local
          : mergeDb(emptyDb(local.settings), local, remote).db; // both kept; a record on both sides → this browser's
    if (fingerprint(result) !== fingerprint(local)) { this.host.backup(local); this.host.setLocal(result); }
    this.state = { sheet: found, stamp };
    if (fingerprint(result) !== fingerprint(remote)) await this.push(result, stamp, remote);
    else this.commit(result, stamp);
    this.host.onStatus('synced');
    if (this.again) void this.sync().catch(() => undefined);
    return 'joined';
  }

  disconnect() {
    this.state = null;
    this.base = null;
    try { this.kv.removeItem(STATE_KEY); this.kv.removeItem(BASE_KEY); } catch { /* ignore */ }
    this.host.onStatus('off');
  }

  /** Safe to call often: one sync at a time; calls made meanwhile run one more round. */
  sync(): Promise<void> {
    if (!this.state) return Promise.resolve();
    if (this.running) { this.again = true; return this.running; }
    this.running = (async () => {
      try {
        do { this.again = false; await this.once(); } while (this.again && this.state);
      } finally { this.running = null; }
    })();
    return this.running;
  }

  private async once() {
    const st = this.state!;
    try {
      const local0 = this.host.getLocal();
      const dirty = !this.base || fingerprint(local0) !== fingerprint(this.base);
      const remoteStamp = await this.api.readStamp(st.sheet.id);
      if (remoteStamp === st.stamp) {
        if (dirty) {
          this.host.onStatus('syncing');
          await this.push(this.host.getLocal(), st.stamp, this.base);
        }
        this.host.onStatus('synced');
        return;
      }
      // Someone else saved (another device, or a hand edit in the sheet): bring it in.
      this.host.onStatus('syncing');
      const tabs = await this.api.readTabs(st.sheet.id);
      const stamp = stampOf(tabs[META_TAB]);
      const local = this.host.getLocal(); // the very latest, right before applying
      const remote = tabsToDb(tabs, local);
      const base = this.base ?? emptyDb(local.settings);
      const { db: merged, conflicts } = mergeDb(base, local, remote);
      if (fingerprint(merged) !== fingerprint(local)) this.host.setLocal(merged);
      if (fingerprint(merged) !== fingerprint(remote)) await this.push(merged, stamp, remote);
      else this.commit(merged, stamp);
      this.host.onStatus('synced', conflicts
        ? `${conflicts} record${conflicts === 1 ? ' was' : 's were'} changed on two devices at once; this device’s version was kept.`
        : undefined);
    } catch (e) {
      if (e instanceof AuthNeeded) this.host.onStatus('signin', e.message);
      else if (e instanceof Offline) this.host.onStatus('offline', e.message);
      else this.host.onStatus('error', (e as Error).message);
      throw e;
    }
  }
}
