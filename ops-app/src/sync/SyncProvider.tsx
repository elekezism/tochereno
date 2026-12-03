import { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState, type ReactNode } from 'react';
import { useStore } from '../data/store';
import type { DB } from '../data/types';
import { Modal } from '../components/ui';
import { downloadFile } from '../pages/biz/util';
import { today } from '../lib/format';
import { SyncEngine, type FirstChoice, type Status } from './engine';
import { googleApi, hasToken, loadGis, signIn, signOut, type SheetRef } from './google';

const CLIENT_KEY = 'toche-ops.google-client-id';
/** The Google OAuth client for tochereno.com (public, not a secret). Settings can override it. */
const BUILT_IN_CLIENT_ID = '146006199198-sop561prc6eon49uivmgjpeqd3lvon2e.apps.googleusercontent.com';
export const BACKUP_KEY = 'toche-ops.backup.before-sync';

function deviceName(): string {
  const ua = navigator.userAgent;
  const os = /iPhone|iPad/.test(ua) ? 'iPhone/iPad' : /Android/.test(ua) ? 'Android' : /Windows/.test(ua) ? 'Windows' : /Mac/.test(ua) ? 'Mac' : 'Device';
  const br = /Edg\//.test(ua) ? 'Edge' : /Chrome\//.test(ua) ? 'Chrome' : /Firefox\//.test(ua) ? 'Firefox' : /Safari\//.test(ua) ? 'Safari' : 'browser';
  return `${os} · ${br}`;
}

export interface SyncCtx {
  status: Status;
  detail?: string;
  lastSynced?: Date;
  sheet?: SheetRef;
  clientId: string;
  setClientId(id: string): void;
  connect(): Promise<void>;
  reconnect(): Promise<void>;
  syncNow(): Promise<void>;
  disconnect(): Promise<void>;
}

const Ctx = createContext<SyncCtx | null>(null);
const noop = async () => undefined;
/** Outside a SyncProvider (tests rendering one page) sync simply reads as "off". */
const OFF: SyncCtx = { status: 'off', clientId: '', setClientId: () => undefined, connect: noop, reconnect: noop, syncNow: noop, disconnect: noop };
export const useSync = () => useContext(Ctx) ?? OFF;

type Pending = { info: { sheetRecords: number; browserRecords: number; sheet: SheetRef }; resolve: (c: FirstChoice | null) => void };

export function SyncProvider({ children }: { children: ReactNode }) {
  const store = useStore();
  const dbRef = useRef(store.db);
  dbRef.current = store.db;
  const replaceRef = useRef(store.replaceAll);
  replaceRef.current = store.replaceAll;

  const [clientId, setClientIdState] = useState(() => {
    try { return localStorage.getItem(CLIENT_KEY) || BUILT_IN_CLIENT_ID; } catch { return BUILT_IN_CLIENT_ID; }
  });
  const [status, setStatus] = useState<Status>('off');
  const [detail, setDetail] = useState<string>();
  const [lastSynced, setLastSynced] = useState<Date>();
  const [pending, setPending] = useState<Pending | null>(null);
  const [, bump] = useState(0);

  const engine = useMemo(
    () => new SyncEngine(googleApi, {
      getLocal: () => dbRef.current,
      setLocal: (db: DB) => { dbRef.current = db; replaceRef.current(db); },
      choose: (info) => new Promise((resolve) => setPending({ info, resolve })),
      backup: (db: DB) => {
        const text = JSON.stringify(db, null, 2);
        try { localStorage.setItem(BACKUP_KEY, text); } catch { /* too big for storage: the download still has it */ }
        downloadFile(`toche-ops-backup-before-sync-${today()}.json`, text, 'application/json');
      },
      onStatus: (s, d) => {
        setStatus(s);
        setDetail(d);
        if (s === 'synced') setLastSynced(new Date());
        bump((n) => n + 1);
      },
      device: deviceName(),
    }),
    [],
  );

  // Connected earlier on this device: Google needs a click to sign in again after a reload.
  useEffect(() => {
    if (engine.connected) setStatus(hasToken() ? 'synced' : 'signin');
  }, [engine]);
  useEffect(() => { if (clientId) loadGis().catch(() => undefined); }, [clientId]);

  const run = useCallback(() => { if (engine.connected && hasToken()) engine.sync().catch(() => undefined); }, [engine]);

  // Upload shortly after each change.
  const first = useRef(true);
  useEffect(() => {
    if (first.current) { first.current = false; return; }
    const t = setTimeout(run, 2000);
    return () => clearTimeout(t);
  }, [store.db, run]);

  // Pick up other devices' changes: every 30 s while the page is visible, and on focus/online.
  useEffect(() => {
    const tick = () => { if (document.visibilityState === 'visible') run(); };
    const iv = setInterval(tick, 30000);
    window.addEventListener('focus', tick);
    window.addEventListener('online', tick);
    document.addEventListener('visibilitychange', tick);
    return () => {
      clearInterval(iv);
      window.removeEventListener('focus', tick);
      window.removeEventListener('online', tick);
      document.removeEventListener('visibilitychange', tick);
    };
  }, [run]);

  const fail = (e: unknown) => { setStatus((s) => (s === 'syncing' ? 'error' : s)); setDetail((e as Error).message); };

  const ctx: SyncCtx = {
    status, detail, lastSynced, sheet: engine.state?.sheet, clientId,
    setClientId: (id) => {
      const v = id.trim();
      setClientIdState(v || BUILT_IN_CLIENT_ID);
      try { if (v) localStorage.setItem(CLIENT_KEY, v); else localStorage.removeItem(CLIENT_KEY); } catch { /* ignore */ }
    },
    connect: async () => {
      try {
        await signIn(clientId, true);
        await engine.connect();
      } catch (e) { fail(e); }
    },
    reconnect: async () => {
      try { await signIn(clientId); await engine.sync(); } catch (e) { fail(e); }
    },
    syncNow: async () => { try { await engine.sync(); } catch { /* status already shows it */ } },
    disconnect: async () => { await signOut(); engine.disconnect(); setLastSynced(undefined); },
  };

  return (
    <Ctx.Provider value={ctx}>
      {children}
      {pending && (
        <Modal title="This browser and the sheet both have data" onClose={() => { pending.resolve(null); setPending(null); }}>
          <p className="muted" style={{ marginBottom: 12 }}>
            The Google Sheet “{pending.info.sheet.name}” has {pending.info.sheetRecords} records and this browser has {pending.info.browserRecords}, and they differ.
            Whatever you pick, a backup file of this browser’s data is downloaded first.
          </p>
          <div className="stack" style={{ gap: 8 }}>
            {([
              ['use-sheet', 'Use the sheet’s data (recommended)', 'This browser switches to the shared data. Pick this on a second device.'],
              ['merge', 'Combine both', 'Keeps every record from both; where the same record differs, this browser’s version wins.'],
              ['use-browser', 'Replace the sheet with this browser’s data', 'Other devices will switch to this browser’s data.'],
            ] as const).map(([value, label, hint]) => (
              <button key={value} className={`btn ${value === 'use-sheet' ? 'primary' : ''}`} style={{ justifyContent: 'flex-start', textAlign: 'left', height: 'auto', padding: '10px 14px', flexDirection: 'column', alignItems: 'flex-start' }}
                onClick={() => { pending.resolve(value); setPending(null); }}>
                <b>{label}</b>
                <span className="small" style={{ opacity: 0.8 }}>{hint}</span>
              </button>
            ))}
          </div>
        </Modal>
      )}
    </Ctx.Provider>
  );
}
