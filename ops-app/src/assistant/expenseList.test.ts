import { expect, test } from 'vitest';
import { createSeed } from '../data/seed';
import { withDefaults } from '../data/store';
import { buildSteps, expandExpenseList, groundActions } from './plan';

const MSG = 'Add those expenses to Co Nhi Foundation\n371.66 lowes\n150 rent tools\n411.63 lowes\n2000 concrete';
// What the model actually answered: only 2 of the 4 lines.
const MODEL = [
  { type: 'add_expense', project: 'Co Nhi Foundation', amount: 371.66, category: 'Equipment', vendor: "Lowe's", date: 'today' },
  { type: 'add_expense', project: 'Concrete', amount: 2000, category: 'Equipment', vendor: "Lowe's", date: 'today' },
];

function realishDb() {
  const db = createSeed();
  db.clients.push({ id: 'c_nhi', name: 'Co Nhi', email: '', phone: '', address: '', createdAt: '2026-12-01' });
  // Synced through Google Sheets before the fix: blank text fields came back missing.
  const p = { ...db.projects[0]!, id: 'p_nhi', name: 'Concrete Foundation', clientId: 'c_nhi' } as Record<string, unknown>;
  delete p.address;
  db.projects.push(p as never);
  return db;
}

test('a list of expenses: every line becomes an expense on the named project', () => {
  const actions = expandExpenseList(MSG, MODEL);
  expect(actions.map((a) => [a.amount, a.vendor, a.category])).toEqual([
    [371.66, 'Lowe’s', 'Materials'],
    [150, 'Rent tools', 'Equipment'],
    [411.63, 'Lowe’s', 'Materials'],
    [2000, 'Concrete', 'Materials'],
  ]);
  expect(actions.every((a) => a.project === 'Co Nhi Foundation')).toBe(true);
});

test('records missing a text field (old synced data) no longer crash the assistant', () => {
  const steps = buildSteps(realishDb(), groundActions(MSG, expandExpenseList(MSG, MODEL)));
  expect(steps).toHaveLength(4);
  // "Co Nhi Foundation" finds Co Nhi's "Concrete Foundation".
  expect(steps.every((s) => s.choices[0]!.value === 'p_nhi')).toBe(true);
});

test('loading old data fills the missing fields', () => {
  const db = withDefaults(realishDb());
  expect(db.projects.find((p) => p.id === 'p_nhi')!.address).toBe('');
});

test('a normal one-line message is left to the model', () => {
  const one = [{ type: 'add_expense', project: 'Belinda gate', amount: 250 }];
  expect(expandExpenseList('spent 250 at lowes for belinda gate', one)).toBe(one);
});
