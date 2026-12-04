import { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState, type ReactNode } from 'react';
import type { Collection, DB, ID, ItemOf, Settings } from './types';
import { createSeed } from './seed';
import { fillRequired } from './required';

// Persistence: the whole DB is kept in localStorage under STORAGE_KEY.
// Pages must only change data through the functions returned by useStore().

export const STORAGE_KEY = 'toche-ops.db.v1';

export function uid(prefix = 'id'): ID {
  return `${prefix}_${Math.random().toString(36).slice(2, 9)}${Date.now().toString(36).slice(-3)}`;
}

/** Fills collections added after a backup or saved DB was written (e.g. workerPayments). */
export function withDefaults(db: DB): DB {
  return fillRequired({ ...db, workerPayments: Array.isArray(db.workerPayments) ? db.workerPayments : [] });
}

function safeLoad(): DB | null {
  try {
    const raw = localStorage.getItem(STORAGE_KEY);
    if (!raw) return null;
    const parsed = JSON.parse(raw) as DB;
    if (parsed && parsed.version === 1 && Array.isArray(parsed.projects)) return withDefaults(parsed);
  } catch {
    /* fall through to seed */
  }
  return null;
}

// Returns false when the browser refuses the write (storage full or blocked).
function safeSave(db: DB): boolean {
  try {
    localStorage.setItem(STORAGE_KEY, JSON.stringify(db));
    return true;
  } catch {
    return false; // app keeps working in memory; Layout shows a warning
  }
}

export interface Store {
  db: DB;
  saveFailed: boolean; // true when the last change could not be saved to this browser
  create<C extends Collection>(collection: C, item: Omit<ItemOf<C>, 'id'> & { id?: ID }): ItemOf<C>;
  update<C extends Collection>(collection: C, id: ID, patch: Partial<ItemOf<C>>): void;
  remove<C extends Collection>(collection: C, id: ID): void;
  updateSettings(patch: Partial<Settings>): void;
  resetToSample(): void;
  clearAll(): void;
  exportJson(): string;
  importJson(json: string): void; // throws on invalid data
  replaceAll(db: DB): void; // used by Google Sheets sync to bring in another device's changes
}

const StoreContext = createContext<Store | null>(null);

// Removing a parent also removes rows that point at it, so no page shows orphans.
function cascade(db: DB, collection: Collection, id: ID): DB {
  const next = { ...db } as DB;
  if (collection === 'projects') {
    next.bookings = db.bookings.filter((b) => b.projectId !== id);
    next.tasks = db.tasks.filter((t) => t.projectId !== id);
    next.invoices = db.invoices.filter((i) => i.projectId !== id);
    next.expenses = db.expenses.filter((e) => e.projectId !== id);
    next.timeEntries = db.timeEntries.filter((t) => t.projectId !== id);
    next.documents = db.documents.filter((d) => d.projectId !== id);
    next.estimates = db.estimates.map((e) => (e.projectId === id ? { ...e, projectId: undefined } : e));
  }
  if (collection === 'clients') {
    const projectIds = db.projects.filter((p) => p.clientId === id).map((p) => p.id);
    let acc = next;
    for (const pid of projectIds) acc = cascade(acc, 'projects', pid);
    acc.projects = acc.projects.filter((p) => p.clientId !== id);
    acc.estimates = acc.estimates.filter((e) => e.clientId !== id);
    acc.invoices = acc.invoices.filter((i) => i.clientId !== id);
    return acc;
  }
  if (collection === 'team') {
    next.bookings = db.bookings.filter((b) => b.memberId !== id);
    next.timeEntries = db.timeEntries.filter((t) => t.memberId !== id);
    next.workerPayments = db.workerPayments.filter((p) => p.memberId !== id);
    next.tasks = db.tasks.map((t) => (t.assigneeId === id ? { ...t, assigneeId: undefined } : t));
  }
  if (collection === 'bookings') {
    next.bookings = db.bookings.map((b) => (b.dependsOn === id ? { ...b, dependsOn: undefined } : b));
  }
  return next;
}

export function StoreProvider({ children, initial }: { children: ReactNode; initial?: DB }) {
  const [db, setDb] = useState<DB>(() => (initial ? withDefaults(initial) : null) ?? safeLoad() ?? createSeed());
  const first = useRef(true);
  const [saveFailed, setSaveFailed] = useState(false);

  useEffect(() => {
    if (first.current) {
      first.current = false;
      if (!initial) setSaveFailed(!safeSave(db));
      return;
    }
    setSaveFailed(!safeSave(db));
  }, [db, initial]);

  const create = useCallback(<C extends Collection>(collection: C, item: Omit<ItemOf<C>, 'id'> & { id?: ID }) => {
    const full = { ...item, id: item.id ?? uid(collection.slice(0, 3)) } as ItemOf<C>;
    setDb((d) => ({ ...d, [collection]: [...(d[collection] as ItemOf<C>[]), full] }));
    return full;
  }, []);

  const update = useCallback(<C extends Collection>(collection: C, id: ID, patch: Partial<ItemOf<C>>) => {
    setDb((d) => ({
      ...d,
      [collection]: (d[collection] as ItemOf<C>[]).map((row) => (row.id === id ? { ...row, ...patch, id } : row)),
    }));
  }, []);

  const remove = useCallback(<C extends Collection>(collection: C, id: ID) => {
    setDb((d) => {
      const after = cascade(d, collection, id);
      return { ...after, [collection]: (after[collection] as ItemOf<C>[]).filter((row) => row.id !== id) };
    });
  }, []);

  const store = useMemo<Store>(
    () => ({
      db,
      saveFailed,
      create,
      update,
      remove,
      updateSettings: (patch) => setDb((d) => ({ ...d, settings: { ...d.settings, ...patch } })),
      resetToSample: () => setDb(createSeed()),
      clearAll: () =>
        setDb((d) => ({
          version: 1,
          settings: d.settings,
          team: [],
          clients: [],
          projects: [],
          bookings: [],
          tasks: [],
          estimates: [],
          invoices: [],
          expenses: [],
          timeEntries: [],
          workerPayments: [],
          documents: [],
        })),
      exportJson: () => JSON.stringify(db, null, 2),
      importJson: (json) => {
        const parsed = JSON.parse(json) as DB;
        if (!parsed || parsed.version !== 1 || !Array.isArray(parsed.projects) || !parsed.settings) {
          throw new Error('This file is not a TOCHE Ops backup.');
        }
        setDb(withDefaults(parsed));
      },
      replaceAll: (next) => setDb(withDefaults(next)),
    }),
    [db, saveFailed, create, update, remove],
  );

  return <StoreContext.Provider value={store}>{children}</StoreContext.Provider>;
}

export function useStore(): Store {
  const s = useContext(StoreContext);
  if (!s) throw new Error('useStore must be used inside <StoreProvider>');
  return s;
}

// Lookup helper: const byId = useLookup('clients'); byId(project.clientId)?.name
export function useLookup<C extends Collection>(collection: C) {
  const { db } = useStore();
  return useMemo(() => {
    const map = new Map<ID, ItemOf<C>>();
    for (const row of db[collection] as ItemOf<C>[]) map.set(row.id, row);
    return (id?: ID) => (id ? map.get(id) : undefined);
  }, [db, collection]);
}
