import type { Booking, DB, Expense, Invoice, LineItem, Project, Task, TeamMember, TimeEntry } from './types';
import { addDays, startOfWeek, today } from '../lib/format';

// Deterministic pseudo-random so the sample looks the same on every reset.
function rng(seed: number) {
  let s = seed;
  return () => {
    s = (s * 1664525 + 1013904223) % 4294967296;
    return s / 4294967296;
  };
}

const li = (id: string, description: string, qty: number, unit: string, unitPrice: number): LineItem => ({
  id,
  description,
  qty,
  unit,
  unitPrice,
});

export function createSeed(): DB {
  const t = today();
  const rand = rng(42);

  const team: TeamMember[] = [
    { id: 'tm_marco', name: 'Marco Toche', role: 'Owner · Project manager', trade: 'General', initials: 'MT', phone: '(555) 201-4410', email: 'marco@example.com', hourlyRate: 65, weeklyCapacityHours: 45, active: true },
    { id: 'tm_lucia', name: 'Lucia Ramos', role: 'Site lead', trade: 'Carpentry', initials: 'LR', phone: '(555) 201-4411', email: 'lucia@example.com', hourlyRate: 48, weeklyCapacityHours: 40, active: true },
    { id: 'tm_sade', name: 'Sade Okafor', role: 'Electrician', trade: 'Electrical', initials: 'SO', phone: '(555) 201-4412', email: 'sade@example.com', hourlyRate: 55, weeklyCapacityHours: 40, active: true },
    { id: 'tm_aiko', name: 'Aiko Mori', role: 'Plumber', trade: 'Plumbing', initials: 'AM', phone: '(555) 201-4413', email: 'aiko@example.com', hourlyRate: 52, weeklyCapacityHours: 36, active: true },
    { id: 'tm_ravi', name: 'Ravi Patel', role: 'Carpenter', trade: 'Carpentry', initials: 'RP', phone: '(555) 201-4414', email: 'ravi@example.com', hourlyRate: 42, weeklyCapacityHours: 40, active: true },
    { id: 'tm_theo', name: 'Theo Brandt', role: 'Concrete & framing', trade: 'Concrete', initials: 'TB', phone: '(555) 201-4415', email: 'theo@example.com', hourlyRate: 44, weeklyCapacityHours: 40, active: true },
    { id: 'tm_kofi', name: 'Kofi Mensah', role: 'Painter · finisher', trade: 'Painting', initials: 'KM', phone: '(555) 201-4416', email: 'kofi@example.com', hourlyRate: 38, weeklyCapacityHours: 32, active: true },
  ];

  const clients = [
    { id: 'cl_avon', name: 'Dana Whitfield', company: 'Avonvale Properties', email: 'dana@avonvale.example', phone: '(555) 300-1001', address: '18 Avonvale Rd', notes: 'Prefers email. Manages 6 rental units.', createdAt: addDays(t, -210) },
    { id: 'cl_chen', name: 'Wei & Mara Chen', email: 'chen.family@example.com', phone: '(555) 300-1002', address: '42 Mill Lane', createdAt: addDays(t, -120) },
    { id: 'cl_wren', name: 'Ollie Grant', company: 'Wren Street Café', email: 'ollie@wrencafe.example', phone: '(555) 300-1003', address: '7 Wren St', notes: 'Café must stay open weekdays 7–3.', createdAt: addDays(t, -95) },
    { id: 'cl_hart', name: 'Priya Hartley', email: 'priya.h@example.com', phone: '(555) 300-1004', address: '113 Harbourside Dr', createdAt: addDays(t, -60) },
    { id: 'cl_lark', name: 'Facilities Office', company: 'Larkhill School District', email: 'facilities@larkhill.example', phone: '(555) 300-1005', address: '1 Larkhill Ave', createdAt: addDays(t, -300) },
    { id: 'cl_rios', name: 'Jorge Rios', email: 'jrios@example.com', phone: '(555) 300-1006', address: '9 Cobbler’s Yard', createdAt: addDays(t, -20) },
  ];

  const projects: Project[] = [
    { id: 'pr_mill', name: 'Mill Lane kitchen & bath', clientId: 'cl_chen', address: '42 Mill Lane', type: 'Kitchen & bath', stage: 'In progress', startDate: addDays(t, -38), endDate: addDays(t, 12), contractValue: 86500, budget: 61000, progress: 72, managerId: 'tm_lucia', createdAt: addDays(t, -60) },
    { id: 'pr_wren', name: 'Wren Street café fit-out', clientId: 'cl_wren', address: '7 Wren St', type: 'Commercial', stage: 'In progress', startDate: addDays(t, -21), endDate: addDays(t, 30), contractValue: 124000, budget: 92000, progress: 41, managerId: 'tm_marco', createdAt: addDays(t, -50) },
    { id: 'pr_lark', name: 'Larkhill library re-roof', clientId: 'cl_lark', address: '1 Larkhill Ave', type: 'Repair', stage: 'Punch list', startDate: addDays(t, -70), endDate: addDays(t, 3), contractValue: 158000, budget: 121000, progress: 95, managerId: 'tm_marco', createdAt: addDays(t, -110) },
    { id: 'pr_harb', name: 'Harbourside loft conversion', clientId: 'cl_hart', address: '113 Harbourside Dr', type: 'Addition', stage: 'Scheduled', startDate: addDays(t, 9), endDate: addDays(t, 70), contractValue: 97500, budget: 71000, progress: 0, managerId: 'tm_lucia', createdAt: addDays(t, -30) },
    { id: 'pr_avon', name: 'Avonvale unit 4 turnover', clientId: 'cl_avon', address: '18 Avonvale Rd, Unit 4', type: 'Renovation', stage: 'In progress', startDate: addDays(t, -9), endDate: addDays(t, 6), contractValue: 18400, budget: 12900, progress: 58, managerId: 'tm_ravi', createdAt: addDays(t, -25) },
    { id: 'pr_cobb', name: 'Cobbler’s Yard deck & pergola', clientId: 'cl_rios', address: '9 Cobbler’s Yard', type: 'Deck & outdoor', stage: 'Estimating', startDate: addDays(t, 25), endDate: addDays(t, 45), contractValue: 32800, budget: 23500, progress: 0, managerId: 'tm_ravi', createdAt: addDays(t, -12) },
    { id: 'pr_avon2', name: 'Avonvale exterior paint', clientId: 'cl_avon', address: '18 Avonvale Rd', type: 'Renovation', stage: 'Complete', startDate: addDays(t, -120), endDate: addDays(t, -96), contractValue: 24600, budget: 17200, progress: 100, managerId: 'tm_kofi', createdAt: addDays(t, -150) },
    { id: 'pr_lead', name: 'Garage ADU enquiry', clientId: 'cl_hart', address: '113 Harbourside Dr', type: 'New build', stage: 'Lead', startDate: addDays(t, 90), endDate: addDays(t, 200), contractValue: 210000, budget: 160000, progress: 0, managerId: 'tm_marco', createdAt: addDays(t, -3) },
  ];

  // Today's planner, with connector dependencies like the reference design.
  const b = (id: string, projectId: string, memberId: string, start: string, end: string, title: string, kind: Booking['kind'], dependsOn?: string, date = t): Booking => ({ id, projectId, memberId, date, start, end, title, kind, dependsOn });
  const bookings: Booking[] = [
    b('bk_1', 'pr_lark', 'tm_marco', '08:00', '09:30', 'Library roof walk-through', 'Inspection'),
    b('bk_2', 'pr_lark', 'tm_theo', '09:30', '12:00', 'Flashing & gutter fixes', 'Site work', 'bk_1'),
    b('bk_3', 'pr_wren', 'tm_sade', '07:30', '11:00', 'Café rough-in electrical', 'Site work'),
    b('bk_4', 'pr_wren', 'tm_aiko', '11:00', '14:30', 'Café sink & grease trap', 'Site work', 'bk_3'),
    b('bk_5', 'pr_mill', 'tm_lucia', '08:00', '12:00', 'Cabinet install', 'Site work'),
    b('bk_6', 'pr_mill', 'tm_ravi', '13:00', '16:30', 'Countertop template', 'Site work', 'bk_5'),
    b('bk_7', 'pr_avon', 'tm_kofi', '09:00', '15:00', 'Unit 4 paint – 2nd coat', 'Site work'),
    b('bk_8', 'pr_avon', 'tm_marco', '14:00', '14:45', 'Client call – Avonvale', 'Client meeting'),
    b('bk_9', 'pr_harb', 'tm_marco', '16:00', '17:00', 'Loft fee proposal review', 'Client meeting'),
    b('bk_10', 'pr_wren', 'tm_theo', '13:00', '16:00', 'Café counter framing', 'Site work', 'bk_3'),
    b('bk_11', 'pr_cobb', 'tm_ravi', '07:30', '08:30', 'Deck site measure', 'Estimate visit'),
    b('bk_12', 'pr_mill', 'tm_lucia', '13:00', '14:00', 'Tile delivery', 'Delivery', 'bk_5'),
  ];
  // A few bookings on the next working days so the week view has content.
  const extra: Booking[] = [];
  let n = 13;
  for (let d = 1; d <= 6; d++) {
    const date = addDays(t, d);
    extra.push(b(`bk_${n++}`, 'pr_wren', 'tm_sade', '08:00', '12:00', 'Café lighting circuits', 'Site work', undefined, date));
    extra.push(b(`bk_${n++}`, 'pr_mill', 'tm_lucia', '08:00', '15:00', d % 2 ? 'Tile backsplash' : 'Bathroom vanity', 'Site work', undefined, date));
    extra.push(b(`bk_${n++}`, d < 4 ? 'pr_avon' : 'pr_harb', 'tm_ravi', '09:00', '16:00', d < 4 ? 'Unit 4 trim & doors' : 'Loft joist layout', 'Site work', undefined, date));
  }

  const tasks: Task[] = [
    { id: 'ts_1', projectId: 'pr_mill', title: 'Confirm quartz slab colour with client', assigneeId: 'tm_lucia', dueDate: addDays(t, 1), status: 'doing', priority: 'high' },
    { id: 'ts_2', projectId: 'pr_mill', title: 'Order shower valve trim kit', assigneeId: 'tm_aiko', dueDate: addDays(t, 2), status: 'todo', priority: 'medium' },
    { id: 'ts_3', projectId: 'pr_wren', title: 'Submit health dept. plan review', assigneeId: 'tm_marco', dueDate: addDays(t, -1), status: 'todo', priority: 'high' },
    { id: 'ts_4', projectId: 'pr_wren', title: 'Panel schedule for kitchen line', assigneeId: 'tm_sade', dueDate: addDays(t, 3), status: 'doing', priority: 'medium' },
    { id: 'ts_5', projectId: 'pr_lark', title: 'Final roof inspection sign-off', assigneeId: 'tm_marco', dueDate: addDays(t, 2), status: 'todo', priority: 'high' },
    { id: 'ts_6', projectId: 'pr_lark', title: 'Haul away tear-off dumpster', assigneeId: 'tm_theo', dueDate: addDays(t, 1), status: 'done', priority: 'low' },
    { id: 'ts_7', projectId: 'pr_avon', title: 'Replace bedroom door hardware', assigneeId: 'tm_ravi', dueDate: addDays(t, 3), status: 'todo', priority: 'low' },
    { id: 'ts_8', projectId: 'pr_harb', title: 'Pull building permit', assigneeId: 'tm_marco', dueDate: addDays(t, 5), status: 'doing', priority: 'high' },
    { id: 'ts_9', projectId: 'pr_cobb', title: 'Send deck estimate', assigneeId: 'tm_ravi', dueDate: addDays(t, 2), status: 'todo', priority: 'medium' },
  ];

  const estimates = [
    { id: 'es_1', number: 'EST-1041', clientId: 'cl_rios', projectId: 'pr_cobb', title: 'Cedar deck 16×20 with pergola', status: 'Sent' as const, taxRate: 8, createdAt: addDays(t, -6), validUntil: addDays(t, 24), lineItems: [li('l1', 'Footings & posts', 12, 'ea', 340), li('l2', 'Cedar decking', 320, 'sq ft', 42), li('l3', 'Pergola kit & install', 1, 'lot', 7400), li('l4', 'Railing', 48, 'ft', 95)] },
    { id: 'es_2', number: 'EST-1042', clientId: 'cl_hart', projectId: 'pr_lead', title: 'Garage ADU – preliminary', status: 'Draft' as const, taxRate: 8, createdAt: addDays(t, -2), validUntil: addDays(t, 28), lineItems: [li('l1', 'Design & permits', 1, 'lot', 14500), li('l2', 'Foundation & framing', 1, 'lot', 68000), li('l3', 'MEP rough-in', 1, 'lot', 39000)] },
    { id: 'es_3', number: 'EST-1038', clientId: 'cl_hart', projectId: 'pr_harb', title: 'Harbourside loft conversion', status: 'Accepted' as const, taxRate: 8, createdAt: addDays(t, -40), validUntil: addDays(t, -10), lineItems: [li('l1', 'Structural & framing', 1, 'lot', 41000), li('l2', 'Dormer & windows', 1, 'lot', 22500), li('l3', 'Finishes', 1, 'lot', 26800)] },
    { id: 'es_4', number: 'EST-1036', clientId: 'cl_avon', title: 'Unit 2 bathroom refresh', status: 'Declined' as const, taxRate: 8, createdAt: addDays(t, -55), validUntil: addDays(t, -25), lineItems: [li('l1', 'Tub surround & tile', 1, 'lot', 6900)] },
  ];

  const inv = (id: string, number: string, clientId: string, projectId: string, status: Invoice['status'], issue: number, amount: number, desc: string, paid?: number): Invoice => ({
    id, number, clientId, projectId, status, taxRate: 0,
    issueDate: addDays(t, issue), dueDate: addDays(t, issue + 30), paidDate: paid !== undefined ? addDays(t, paid) : undefined,
    lineItems: [li('l1', desc, 1, 'lot', amount)],
  });
  const invoices: Invoice[] = [
    inv('in_1', 'INV-2024', 'cl_avon', 'pr_avon2', 'Paid', -100, 12300, 'Exterior paint – deposit 50%', -92),
    inv('in_2', 'INV-2025', 'cl_avon', 'pr_avon2', 'Paid', -94, 12300, 'Exterior paint – completion', -70),
    inv('in_3', 'INV-2026', 'cl_lark', 'pr_lark', 'Paid', -68, 47400, 'Re-roof – mobilisation 30%', -50),
    inv('in_4', 'INV-2027', 'cl_chen', 'pr_mill', 'Paid', -38, 25950, 'Kitchen & bath – deposit 30%', -33),
    inv('in_5', 'INV-2028', 'cl_lark', 'pr_lark', 'Paid', -35, 63200, 'Re-roof – progress 40%', -12),
    inv('in_6', 'INV-2029', 'cl_wren', 'pr_wren', 'Paid', -21, 37200, 'Café fit-out – deposit 30%', -16),
    inv('in_7', 'INV-2030', 'cl_chen', 'pr_mill', 'Overdue', -40, 8400, 'Change order – relocate island plumbing'),
    inv('in_8', 'INV-2031', 'cl_chen', 'pr_mill', 'Sent', -8, 34600, 'Kitchen & bath – progress 40%'),
    inv('in_9', 'INV-2032', 'cl_avon', 'pr_avon', 'Sent', -5, 9200, 'Unit 4 turnover – 50%'),
    inv('in_10', 'INV-2033', 'cl_wren', 'pr_wren', 'Draft', 0, 24800, 'Café fit-out – progress 20%'),
  ];

  const expenses: Expense[] = [];
  const vendors: Record<Expense['category'], string[]> = {
    Materials: ['Harbor Lumber', 'BuildMart', 'Tile Depot', 'Cascade Supply'],
    Subcontractor: ['Summit Drywall', 'ProSeal Roofing', 'Apex HVAC'],
    Equipment: ['RentAll', 'Sunbelt Rentals'],
    Permits: ['City Building Dept.'],
    Fuel: ['Shell', 'Costco Gas'],
    Other: ['Waste Haulers Inc.'],
  };
  const activeProjects = projects.filter((p) => p.stage !== 'Lead' && p.stage !== 'Estimating' && p.stage !== 'Scheduled');
  let e = 1;
  for (const p of activeProjects) {
    const span = Math.max(1, (Math.min(new Date().getTime(), new Date(p.endDate).getTime()) - new Date(p.startDate).getTime()) / 86400000);
    const count = 6 + Math.floor(rand() * 6);
    for (let i = 0; i < count; i++) {
      const cats: Expense['category'][] = ['Materials', 'Materials', 'Materials', 'Subcontractor', 'Equipment', 'Fuel', 'Permits', 'Other'];
      const category = cats[Math.floor(rand() * cats.length)]!;
      const base = category === 'Subcontractor' ? 6000 : category === 'Materials' ? 2600 : category === 'Permits' ? 900 : 380;
      expenses.push({
        id: `ex_${e++}`,
        projectId: p.id,
        category,
        vendor: vendors[category][Math.floor(rand() * vendors[category].length)]!,
        amount: Math.round(base * (0.4 + rand() * 1.4)),
        date: addDays(p.startDate, Math.floor(rand() * span)),
      });
    }
  }

  // ~12 weeks of time entries for Reports.
  const timeEntries: TimeEntry[] = [];
  const weekStart = startOfWeek(t);
  let te = 1;
  for (let w = 11; w >= 0; w--) {
    const ws = addDays(weekStart, -7 * w);
    for (const m of team) {
      for (let d = 0; d < 5; d++) {
        const date = addDays(ws, d);
        if (date > t) continue;
        const candidates = projects.filter((p) => p.startDate <= date && p.endDate >= date && p.stage !== 'Lead' && p.stage !== 'Estimating');
        if (!candidates.length || rand() < 0.12) continue;
        const p = candidates[Math.floor(rand() * candidates.length)]!;
        timeEntries.push({ id: `te_${te++}`, memberId: m.id, projectId: p.id, date, hours: Math.round((5 + rand() * 4) * 2) / 2 });
      }
    }
  }

  const documents = [
    { id: 'dc_1', projectId: 'pr_wren', name: 'Wren St café – floor plan rev C.pdf', kind: 'Drawing' as const, uploadedAt: addDays(t, -2), sizeKb: 842 },
    { id: 'dc_2', projectId: 'pr_lark', name: 'Snagging list 17-11.pdf', kind: 'Other' as const, uploadedAt: addDays(t, -1), sizeKb: 215 },
    { id: 'dc_3', projectId: 'pr_mill', name: 'Kitchen elevations.pdf', kind: 'Drawing' as const, uploadedAt: addDays(t, -12), sizeKb: 1310 },
    { id: 'dc_4', projectId: 'pr_harb', name: 'Building permit application.pdf', kind: 'Permit' as const, uploadedAt: addDays(t, -4), sizeKb: 390 },
    { id: 'dc_5', projectId: 'pr_mill', name: 'Signed contract – Chen.pdf', kind: 'Contract' as const, uploadedAt: addDays(t, -58), sizeKb: 520 },
  ];

  return {
    version: 1,
    settings: { companyName: 'TOCHE Reno', currency: 'USD', defaultTaxRate: 8, workdayStart: '07:00', workdayEnd: '18:00' },
    team,
    clients,
    projects,
    bookings: [...bookings, ...extra],
    tasks,
    estimates,
    invoices,
    expenses,
    timeEntries,
    workerPayments: [],
    documents,
  };
}
