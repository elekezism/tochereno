import { act, renderHook } from '@testing-library/react';
import type { ReactNode } from 'react';
import { StoreProvider, STORAGE_KEY, useStore } from './store';
import { createSeed } from './seed';
import { lineItemsTotal } from '../lib/format';

const wrap = ({ children }: { children: ReactNode }) => <StoreProvider>{children}</StoreProvider>;

beforeEach(() => localStorage.clear());

test('seed data is internally consistent', () => {
  const db = createSeed();
  const ids = (rows: { id: string }[]) => new Set(rows.map((r) => r.id));
  const projects = ids(db.projects), team = ids(db.team), clients = ids(db.clients), bookings = ids(db.bookings);
  for (const p of db.projects) { expect(clients.has(p.clientId)).toBe(true); expect(team.has(p.managerId)).toBe(true); }
  for (const b of db.bookings) {
    expect(projects.has(b.projectId)).toBe(true);
    expect(team.has(b.memberId)).toBe(true);
    if (b.dependsOn) expect(bookings.has(b.dependsOn)).toBe(true);
    expect(b.start < b.end).toBe(true);
  }
  for (const i of db.invoices) expect(projects.has(i.projectId)).toBe(true);
  for (const t of db.timeEntries) expect(projects.has(t.projectId) && team.has(t.memberId)).toBe(true);
  expect(db.timeEntries.length).toBeGreaterThan(100);
});

test('create, update, remove persist to localStorage', () => {
  const { result } = renderHook(() => useStore(), { wrapper: wrap });
  let id = '';
  act(() => {
    id = result.current.create('clients', { name: 'Test Client', email: 't@x.com', phone: '1', address: 'A', createdAt: '2026-01-01' }).id;
  });
  act(() => result.current.update('clients', id, { name: 'Renamed' }));
  expect(result.current.db.clients.find((c) => c.id === id)?.name).toBe('Renamed');
  expect(JSON.parse(localStorage.getItem(STORAGE_KEY)!).clients.some((c: { name: string }) => c.name === 'Renamed')).toBe(true);
  act(() => result.current.remove('clients', id));
  expect(result.current.db.clients.find((c) => c.id === id)).toBeUndefined();
});

test('removing a client cascades to its projects and their rows', () => {
  const { result } = renderHook(() => useStore(), { wrapper: wrap });
  act(() => result.current.remove('clients', 'cl_chen'));
  const db = result.current.db;
  expect(db.projects.some((p) => p.id === 'pr_mill')).toBe(false);
  expect(db.bookings.some((b) => b.projectId === 'pr_mill')).toBe(false);
  expect(db.invoices.some((i) => i.clientId === 'cl_chen')).toBe(false);
  expect(db.timeEntries.some((t) => t.projectId === 'pr_mill')).toBe(false);
});

test('removing a booking clears dependsOn links to it', () => {
  const { result } = renderHook(() => useStore(), { wrapper: wrap });
  act(() => result.current.remove('bookings', 'bk_1'));
  expect(result.current.db.bookings.find((b) => b.id === 'bk_2')?.dependsOn).toBeUndefined();
});

test('export / import round-trip and rejects junk', () => {
  const { result } = renderHook(() => useStore(), { wrapper: wrap });
  const json = result.current.exportJson();
  act(() => result.current.clearAll());
  expect(result.current.db.projects).toHaveLength(0);
  act(() => result.current.importJson(json));
  expect(result.current.db.projects.length).toBeGreaterThan(0);
  expect(() => result.current.importJson('{"hello":1}')).toThrow();
});

test('line item totals include tax', () => {
  const t = lineItemsTotal([{ id: 'a', description: 'x', qty: 2, unit: 'ea', unitPrice: 50 }], 8);
  expect(t).toEqual({ subtotal: 100, tax: 8, total: 108 });
});

test('saveFailed turns on when the browser refuses to store data', () => {
  const { result } = renderHook(() => useStore(), { wrapper: wrap });
  expect(result.current.saveFailed).toBe(false);
  const spy = vi.spyOn(Storage.prototype, 'setItem').mockImplementation(() => { throw new Error('QuotaExceededError'); });
  act(() => { result.current.updateSettings({ companyName: 'Full' }); });
  expect(result.current.saveFailed).toBe(true);
  spy.mockRestore();
  act(() => { result.current.updateSettings({ companyName: 'OK again' }); });
  expect(result.current.saveFailed).toBe(false);
});
