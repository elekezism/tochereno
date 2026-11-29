import { act, renderHook } from '@testing-library/react';
import type { ReactNode } from 'react';
import { StoreProvider, useStore } from '../data/store';
import { createSeed } from '../data/seed';
import { buildSteps, findMember, findProject, resolveDate, similarity, answerQuery } from './plan';
import { calmCaps } from './client';

const BASE = '2026-11-28'; // a Saturday
const wrap = ({ children }: { children: ReactNode }) => <StoreProvider>{children}</StoreProvider>;
beforeEach(() => localStorage.clear());

function setup() {
  const { result } = renderHook(() => useStore(), { wrapper: wrap });
  const confirm = (actions: { type: string; [k: string]: unknown }[], override: Record<string, string> = {}) => {
    const steps = buildSteps(result.current.db, actions, BASE);
    const out: string[] = [];
    for (const s of steps) {
      if (s.answer) { out.push(s.answer); continue; }
      expect(s.error).toBeUndefined();
      const values = { ...Object.fromEntries(s.choices.map((c) => [c.key, c.value])), ...override };
      act(() => { out.push(s.apply!(result.current, values).text); });
    }
    return { steps, out };
  };
  return { result, confirm };
}

test('dates resolve relative to today', () => {
  expect(resolveDate('today', BASE)).toBe(BASE);
  expect(resolveDate('yesterday', BASE)).toBe('2026-11-27');
  expect(resolveDate('last_mon', BASE)).toBe('2026-11-23');
  expect(resolveDate('last_sat', BASE)).toBe('2026-11-21'); // a week ago, not today
  expect(resolveDate('next_fri', BASE)).toBe('2026-12-04');
  expect(resolveDate('11-20', BASE)).toBe('2026-11-20');
  expect(resolveDate('12-20', BASE)).toBe('2026-12-20');
  expect(resolveDate('03-02', BASE)).toBe('2026-03-02');
  expect(resolveDate('nonsense', BASE)).toBe(BASE);
});

test('fuzzy matching tolerates case, apostrophes and typos', () => {
  const db = createSeed();
  expect(similarity("bELINDA'S GATE", 'Belindas gate')).toBeGreaterThan(0.95);
  expect(findProject(db, 'mill lane kitchen')?.id).toBe('pr_mill');
  expect(findProject(db, 'wren st cafe')?.id).toBe('pr_wren');
  expect(findProject(db, "Belinda's gate")).toBeUndefined(); // not in the sample data
  expect(findMember(db, 'ravi')?.id).toBe('tm_ravi');
  expect(findMember(db, 'Lucia Ramos')?.id).toBe('tm_lucia');
  expect(findMember(db, 'Minh')).toBeUndefined();
  expect(findMember(db, 'Al')).toBeUndefined(); // no prefix guessing for people
  expect(findProject(db, 'fence')).toBeUndefined(); // a word that is in no project name
});

test('example 1: new project Belinda\'s gate, estimate $15000 creates client + project', () => {
  const { result, confirm } = setup();
  const { steps } = confirm([{ type: 'create_project', name: "Belinda's gate", client: 'Belinda', value: 15000 }]);
  expect(steps[0]!.choices[0]!.value).toBe('new:Belinda');
  const p = result.current.db.projects.find((x) => x.name === "Belinda's gate")!;
  expect(p.contractValue).toBe(15000);
  expect(p.type).toBe('Deck & outdoor');
  expect(result.current.db.clients.find((c) => c.id === p.clientId)?.name).toBe('Belinda');
});

test('example 2: expense goes to the matching project, even with odd casing', () => {
  const { result, confirm } = setup();
  confirm([{ type: 'create_project', name: "Belinda's gate", client: 'Belinda', value: 15000 }]);
  const { steps, out } = confirm([{ type: 'add_expense', project: "bELINDA'S GATE", amount: 250, category: 'Materials', vendor: "Lowe's", date: 'today' }]);
  const projectId = result.current.db.projects.find((x) => x.name === "Belinda's gate")!.id;
  expect(steps[0]!.choices[0]!.value).toBe(projectId); // matched, not "new:"
  const e = result.current.db.expenses.at(-1)!;
  expect(e).toMatchObject({ projectId, amount: 250, category: 'Materials', vendor: "Lowe's" });
  expect(out[0]).toContain('Belinda');
});

test('expense for an unknown project offers to create it (with client from the name)', () => {
  const { result, confirm } = setup();
  const before = result.current.db.projects.length;
  const { out } = confirm([{ type: 'add_expense', project: "Belinda's gate", amount: 250, category: 'Materials', vendor: "Lowe's" }]);
  expect(out[0]).toContain("to Belinda's gate");
  expect(result.current.db.projects).toHaveLength(before + 1);
  expect(result.current.db.bookings.length).toBeGreaterThan(0);
  const p = result.current.db.projects.at(-1)!;
  expect(result.current.db.clients.find((c) => c.id === p.clientId)?.name).toBe('Belinda');
  expect(result.current.db.expenses.at(-1)!.projectId).toBe(p.id);
});

test('example 3: "Minh worked full day today" adds Minh, a timesheet entry and a planner booking', () => {
  const { result, confirm } = setup();
  const { steps, out } = confirm([{ type: 'log_time', worker: 'Minh', date: 'today', hours: 8 }], { project: 'pr_mill' });
  expect(steps[0]!.choices[0]!.value).toBe('new:Minh');
  expect(out[0]).toMatch(/^Logged 8h for Minh on /); // name of a just-created member is shown
  const minh = result.current.db.team.find((m) => m.name === 'Minh')!;
  expect(minh.initials).toBe('M');
  expect(result.current.db.timeEntries.at(-1)).toMatchObject({ memberId: minh.id, projectId: 'pr_mill', date: BASE, hours: 8 });
  expect(result.current.db.bookings.at(-1)).toMatchObject({ memberId: minh.id, date: BASE, start: '07:00', end: '15:00' });
});

test('log time without a project defaults to what that worker is booked on that day', () => {
  const { result } = setup();
  const day = result.current.db.bookings.find((b) => b.memberId === 'tm_ravi')!.date;
  const steps = buildSteps(result.current.db, [{ type: 'log_time', worker: 'ravi', date: day === BASE ? 'today' : day.slice(5), hours: 8 }], BASE);
  const expected = result.current.db.bookings.find((b) => b.memberId === 'tm_ravi' && b.date === day)!.projectId;
  expect(steps[0]!.choices[1]!.value).toBe(expected);
});

test('explicit start/end times are used and duplicate bookings are not created', () => {
  const { result, confirm } = setup();
  const before = result.current.db.bookings.length;
  // Yesterday Theo had nothing on the planner, so the first log adds a block and the repeat does not.
  confirm([{ type: 'log_time', worker: 'Theo', project: 'larkhill library', date: 'yesterday', hours: 8.5, start: '07:00', end: '15:30' }]);
  confirm([{ type: 'log_time', worker: 'Theo', project: 'larkhill library', date: 'yesterday', hours: 8.5, start: '07:00', end: '15:30' }]);
  expect(result.current.db.bookings.length).toBe(before + 1);
  expect(result.current.db.bookings.at(-1)).toMatchObject({ memberId: 'tm_theo', projectId: 'pr_lark', date: '2026-11-27', start: '07:00', end: '15:30' });
  expect(result.current.db.timeEntries.filter((t) => t.memberId === 'tm_theo' && t.date === '2026-11-27' && t.hours === 8.5)).toHaveLength(2);
});

test('logging time where the worker is already booked does not add a duplicate block', () => {
  const { result, confirm } = setup();
  const before = result.current.db.bookings.length;
  const lark = result.current.db.bookings.find((b) => b.memberId === 'tm_theo' && b.projectId === 'pr_lark')!;
  confirm([{ type: 'log_time', worker: 'Theo', project: 'larkhill', date: lark.date === BASE ? 'today' : lark.date.slice(5), hours: 8 }]);
  expect(result.current.db.bookings.length).toBe(before);
});

test('missing amount blocks confirmation', () => {
  const { result } = setup();
  const [s] = buildSteps(result.current.db, [{ type: 'add_expense', project: 'mill lane', category: 'Materials' }], BASE);
  expect(s!.error).toMatch(/amount/i);
});

test('invoice, payment and stage changes', () => {
  const { result, confirm } = setup();
  confirm([{ type: 'create_invoice', project: 'avonvale unit 4', amount: 9200, note: 'final payment' }]);
  const inv = result.current.db.invoices.at(-1)!;
  expect(inv).toMatchObject({ projectId: 'pr_avon', status: 'Draft', number: 'INV-2034' });
  // A payment that matches the open INV-2032 (9,200) marks that one paid.
  confirm([{ type: 'payment_received', project: 'Avonvale unit 4 turnover', amount: 9200, date: 'today' }]);
  expect(result.current.db.invoices.find((i) => i.number === 'INV-2032')?.status).toBe('Paid');
  confirm([{ type: 'set_stage', project: 'mill lane', stage: 'Punch list' }]);
  expect(result.current.db.projects.find((p) => p.id === 'pr_mill')?.stage).toBe('Punch list');
  confirm([{ type: 'set_progress', project: 'wren street', percent: 55 }]);
  expect(result.current.db.projects.find((p) => p.id === 'pr_wren')?.progress).toBe(55);
});

test('estimate and task', () => {
  const { result, confirm } = setup();
  confirm([{ type: 'create_estimate', client: 'Jorge', title: 'deck and pergola', amount: 32800 }]);
  const est = result.current.db.estimates.at(-1)!;
  expect(est).toMatchObject({ clientId: 'cl_rios', status: 'Draft', number: 'EST-1043' });
  confirm([{ type: 'create_task', title: 'order hinges', project: 'cobblers yard', due: 'next_fri' }]);
  expect(result.current.db.tasks.at(-1)).toMatchObject({ projectId: 'pr_cobb', title: 'Order hinges', dueDate: '2026-12-04' });
});

test('day-rate crew: a full day costs the day rate, half a day half, and pay/advances reduce what is owed', () => {
  const { result, confirm } = setup();
  // Minh is new: log 2 full days + 1 half day, then set his day rate to $200.
  confirm([{ type: 'log_time', worker: 'Minh', date: 'today', hours: 8 }], { project: 'pr_mill' });
  const minh = result.current.db.team.find((m) => m.name === 'Minh')!;
  act(() => result.current.update('team', minh.id, { dayRate: 200 }));
  confirm([{ type: 'log_time', worker: 'Minh', date: 'yesterday', hours: 8 }, { type: 'log_time', worker: 'Minh', date: 'last_wed', hours: 4 }], { project: 'pr_mill' });
  expect(answerQuery(result.current.db, { type: 'query', topic: 'owed', worker: 'minh' }, BASE)).toMatch(/Minh: owed (\$|USD\s?)500(\.00)? \(2\.5 days worked/);

  // "paid minh for 2 days" with no amount uses the day rate; "ứng a Minh 300" is an advance.
  const [pay] = buildSteps(result.current.db, [{ type: 'pay_worker', worker: 'minh', days: 2, date: 'today' }], BASE);
  expect(pay!.choices[0]!.value).toBe(minh.id);
  expect(pay!.title).toMatch(/Pay Minh (\$|USD\s?)400(\.00)?$/);
  confirm([{ type: 'pay_worker', worker: 'minh', days: 2, date: 'today' }, { type: 'pay_worker', worker: 'Minh', amount: 300, kind: 'advance' }]);
  expect(result.current.db.workerPayments).toEqual([
    expect.objectContaining({ memberId: minh.id, amount: 400, kind: 'Wage', days: 2, date: BASE }),
    expect.objectContaining({ memberId: minh.id, amount: 300, kind: 'Advance' }),
  ]);
  expect(answerQuery(result.current.db, { type: 'query', topic: 'owed', worker: 'Minh' }, BASE)).toMatch(/Minh: advanced (\$|USD\s?)200(\.00)? /);

  // Deleting the member removes their pay records too.
  act(() => result.current.remove('team', minh.id));
  expect(result.current.db.workerPayments).toHaveLength(0);
});

test('pay without an amount (and no day rate) blocks confirmation', () => {
  const { result } = setup();
  const [s] = buildSteps(result.current.db, [{ type: 'pay_worker', worker: 'Ravi', days: 3 }], BASE);
  expect(s!.error).toMatch(/amount/i);
});

test('a saved database from before pay tracking still loads', () => {
  const old = createSeed() as Partial<ReturnType<typeof createSeed>>;
  delete old.workerPayments;
  localStorage.setItem('toche-ops.db.v1', JSON.stringify(old));
  const { result } = renderHook(() => useStore(), { wrapper: wrap });
  expect(result.current.db.workerPayments).toEqual([]);
});

test('questions are answered from the data without changing it', () => {
  const { result } = setup();
  const db = result.current.db;
  expect(answerQuery(db, { type: 'query', topic: 'spent', project: 'mill lane' }, BASE)).toMatch(/Mill Lane kitchen & bath: (\$|USD\s?)[\d,]+ spent/); // currency style depends on the machine's locale
  expect(answerQuery(db, { type: 'query', topic: 'unpaid' }, BASE)).toMatch(/open invoices|still to collect/i);
  expect(answerQuery(db, { type: 'query', topic: 'hours', worker: 'nobody here' }, BASE)).toMatch(/couldn’t find/);
  const steps = buildSteps(db, [{ type: 'unknown' }], BASE);
  expect(steps[0]!.answer).toMatch(/I can log things/);
});

test('a client named where a worker was expected still gets the client balance', () => {
  const db = setup().result.current.db;
  // The model put the client in `worker` for "how much Jorge owe me".
  for (const a of [{ topic: 'owed', worker: 'Jorge' }, { topic: 'balance', client: 'jorge' }]) {
    expect(answerQuery(db, { type: 'query', ...a }, BASE)).toMatch(/^Jorge Rios still owes .*Cobbler’s Yard deck & pergola: paid/);
  }
  expect(answerQuery(db, { type: 'query', topic: 'owed', worker: 'Ravi' }, BASE)).toMatch(/^Ravi Patel: (owed|advanced)/);
});

test('"report current project" gives an overview instead of looking for a project called "current"', () => {
  const db = setup().result.current.db;
  for (const project of ['current', 'current projects', 'all jobs', undefined]) {
    const text = answerQuery(db, { type: 'query', topic: 'summary', project }, BASE);
    expect(text).toMatch(/^\d+ active projects?:\n• /);
    expect(text).toMatch(/Mill Lane kitchen & bath/);
  }
  expect(answerQuery(db, { type: 'query', topic: 'projects' }, BASE)).toMatch(/Still to collect/);
  expect(answerQuery(db, { type: 'query', topic: 'profit', project: 'mill lane' }, BASE)).toMatch(/profit so far/);
  expect(answerQuery(db, { type: 'query', topic: 'contact', client: 'Jorge' }, BASE)).toMatch(/Jorge Rios: \(555\) 300-1006/);
  expect(answerQuery(db, { type: 'query', topic: 'tasks' }, BASE)).toMatch(/open tasks?|No open tasks/);
});

test('shouted messages are lowered before they go to the model', () => {
  expect(calmCaps('HOW MUCH BELINDA OWE ME?')).toBe('how much belinda owe me?');
  expect(calmCaps('Paid Minh $400')).toBe('Paid Minh $400');
  expect(calmCaps('ỨNG A HAI 500')).toBe('ứng a hai 500');
});
