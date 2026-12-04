import type { Collection, DB } from './types';

// An empty cell reads back as "no value", but the app expects these fields to always exist
// (a blank address is "", not missing). Fill them in so pages and the assistant never see undefined.
const TEXT = (...k: string[]) => Object.fromEntries(k.map((x) => [x, ''])) as Record<string, unknown>;
const REQUIRED: Record<Collection, Record<string, unknown>> = {
  team: { ...TEXT('name', 'role', 'trade', 'initials', 'phone', 'email'), hourlyRate: 0, weeklyCapacityHours: 40, active: true },
  clients: TEXT('name', 'email', 'phone', 'address', 'createdAt'),
  projects: { ...TEXT('name', 'clientId', 'address', 'type', 'stage', 'startDate', 'endDate', 'managerId', 'createdAt'), contractValue: 0, budget: 0, progress: 0 },
  bookings: TEXT('projectId', 'memberId', 'date', 'start', 'end', 'title', 'kind'),
  tasks: TEXT('projectId', 'title', 'dueDate', 'status', 'priority'),
  estimates: { ...TEXT('number', 'clientId', 'title', 'status', 'createdAt', 'validUntil'), lineItems: [], taxRate: 0 },
  invoices: { ...TEXT('number', 'clientId', 'projectId', 'status', 'issueDate', 'dueDate'), lineItems: [], taxRate: 0 },
  expenses: { ...TEXT('projectId', 'category', 'vendor', 'date'), amount: 0 },
  timeEntries: { ...TEXT('memberId', 'projectId', 'date'), hours: 0 },
  workerPayments: { ...TEXT('memberId', 'date', 'kind'), amount: 0 },
  documents: { ...TEXT('projectId', 'name', 'kind', 'uploadedAt'), sizeKb: 0 },
};
export function withRequired(c: Collection, rec: Record<string, unknown>): Record<string, unknown> {
  const out = { ...rec };
  for (const [k, v] of Object.entries(REQUIRED[c])) if (out[k] === undefined || out[k] === null) out[k] = Array.isArray(v) ? [] : v;
  return out;
}


/** Every record gets the fields the pages rely on (older or synced data may lack them). */
export function fillRequired(db: DB): DB {
  const out = { ...db } as unknown as Record<string, unknown>;
  for (const c of Object.keys(REQUIRED) as Collection[]) out[c] = ((db[c] ?? []) as unknown as Record<string, unknown>[]).map((r) => withRequired(c, r));
  return out as unknown as DB;
}
