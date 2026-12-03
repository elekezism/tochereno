// Three-way merge of whole databases, record by record.
//
// base   = what this device last synced (both sides agreed on it)
// local  = this device now
// remote = the sheet now (changed by another device, or by hand)
//
// A record changed on one side only takes that side's version (deletions included). A record
// changed on both sides keeps this device's version (or stays deleted if either side deleted it)
// and counts as a conflict.

import type { DB } from '../data/types';
import { withDefaults } from '../data/store';
import { COLLECTIONS } from './sheetFormat';

type Row = { id: string } & Record<string, unknown>;
const same = (a: unknown, b: unknown) =>
  JSON.stringify(a, (k, v) => (k === 'dataUrl' ? undefined : v)) === JSON.stringify(b, (k, v) => (k === 'dataUrl' ? undefined : v));

export interface MergeResult { db: DB; conflicts: number }

function mergeRows(base: Row[], local: Row[], remote: Row[]): { rows: Row[]; conflicts: number } {
  const b = new Map(base.map((r) => [r.id, r]));
  const l = new Map(local.map((r) => [r.id, r]));
  const r = new Map(remote.map((x) => [x.id, x]));
  // Keep this device's order, then anything new from the sheet.
  const ids = [...new Set([...local.map((x) => x.id), ...remote.map((x) => x.id)])];
  const rows: Row[] = [];
  let conflicts = 0;
  for (const id of ids) {
    const bv = b.get(id), lv = l.get(id), rv = r.get(id);
    const localChanged = !same(bv, lv);
    const remoteChanged = !same(bv, rv);
    let pick: Row | undefined;
    if (!remoteChanged) pick = lv;
    else if (!localChanged) pick = rv;
    else {
      if (!same(lv, rv)) conflicts++;
      // Both changed: a delete wins (so a deleted project never leaves orphan rows), else this device wins.
      pick = lv && rv ? lv : undefined;
    }
    if (pick) rows.push(pick.dataUrl || !lv?.dataUrl ? pick : { ...pick, dataUrl: lv.dataUrl });
  }
  return { rows, conflicts };
}

export function mergeDb(base: DB, local: DB, remote: DB): MergeResult {
  const out = { ...local } as unknown as Record<string, unknown>;
  let conflicts = 0;
  for (const c of COLLECTIONS) {
    const m = mergeRows((base[c] ?? []) as unknown as Row[], local[c] as unknown as Row[], remote[c] as unknown as Row[]);
    out[c] = m.rows;
    conflicts += m.conflicts;
  }
  // Settings merge per setting.
  const settings: Record<string, unknown> = { ...remote.settings };
  for (const k of new Set([...Object.keys(local.settings), ...Object.keys(remote.settings)])) {
    const bv = (base.settings as unknown as Record<string, unknown>)[k];
    const lv = (local.settings as unknown as Record<string, unknown>)[k];
    const rv = (remote.settings as unknown as Record<string, unknown>)[k];
    if (!same(bv, lv)) settings[k] = lv; // local edit wins over remote
    else settings[k] = rv;
  }
  out.settings = settings;
  return { db: withDefaults(out as unknown as DB), conflicts };
}

