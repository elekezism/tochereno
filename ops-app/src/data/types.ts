// Shared data model for TOCHE Ops. Every page reads and writes through the store
// (src/data/store.tsx) using these types. Dates are ISO strings "YYYY-MM-DD";
// times are "HH:MM" 24h strings. Money is a plain number in the settings currency.

export type ID = string;

export type Trade =
  | 'General'
  | 'Carpentry'
  | 'Electrical'
  | 'Plumbing'
  | 'Concrete'
  | 'Roofing'
  | 'Painting'
  | 'HVAC';

export const TRADES: Trade[] = ['General', 'Carpentry', 'Electrical', 'Plumbing', 'Concrete', 'Roofing', 'Painting', 'HVAC'];

export interface TeamMember {
  id: ID;
  name: string;
  role: string; // e.g. "Site lead", "Carpenter"
  trade: Trade;
  initials: string;
  phone: string;
  email: string;
  hourlyRate: number; // cost to the business per hour (used when there is no day rate)
  /** Set for crew paid by the day (e.g. $200/day). A full day is 8 h, so cost per hour = dayRate / 8. */
  dayRate?: number;
  weeklyCapacityHours: number;
  active: boolean;
}

export interface Client {
  id: ID;
  name: string;
  company?: string;
  email: string;
  phone: string;
  address: string;
  notes?: string;
  createdAt: string;
}

export type ProjectStage = 'Lead' | 'Estimating' | 'Scheduled' | 'In progress' | 'Punch list' | 'Complete';
export const PROJECT_STAGES: ProjectStage[] = ['Lead', 'Estimating', 'Scheduled', 'In progress', 'Punch list', 'Complete'];

export type ProjectType = 'Renovation' | 'New build' | 'Addition' | 'Deck & outdoor' | 'Kitchen & bath' | 'Commercial' | 'Repair';
export const PROJECT_TYPES: ProjectType[] = ['Renovation', 'New build', 'Addition', 'Deck & outdoor', 'Kitchen & bath', 'Commercial', 'Repair'];

export interface Project {
  id: ID;
  name: string;
  clientId: ID;
  address: string;
  type: ProjectType;
  stage: ProjectStage;
  startDate: string;
  endDate: string;
  contractValue: number; // what the client pays
  budget: number; // planned cost
  progress: number; // 0-100
  managerId: ID; // TeamMember id
  notes?: string;
  createdAt: string;
}

export interface Booking {
  // A block of crew time on the Planner timeline.
  id: ID;
  projectId: ID;
  memberId: ID;
  date: string;
  start: string; // "HH:MM"
  end: string; // "HH:MM"
  title: string;
  kind: 'Site work' | 'Inspection' | 'Delivery' | 'Client meeting' | 'Estimate visit';
  dependsOn?: ID; // another booking id; drawn as a connector line
}

export type TaskStatus = 'todo' | 'doing' | 'done';
export interface Task {
  id: ID;
  projectId: ID;
  title: string;
  assigneeId?: ID;
  dueDate: string;
  status: TaskStatus;
  priority: 'low' | 'medium' | 'high';
}

export interface LineItem {
  id: ID;
  description: string;
  qty: number;
  unit: string; // "ea", "sq ft", "hr", "lot"
  unitPrice: number;
}

export type EstimateStatus = 'Draft' | 'Sent' | 'Accepted' | 'Declined';
export interface Estimate {
  id: ID;
  number: string; // "EST-1042"
  clientId: ID;
  projectId?: ID;
  title: string;
  status: EstimateStatus;
  lineItems: LineItem[];
  taxRate: number; // percent, e.g. 8.875
  createdAt: string;
  validUntil: string;
}

export type InvoiceStatus = 'Draft' | 'Sent' | 'Paid' | 'Overdue';
export interface Invoice {
  id: ID;
  number: string; // "INV-2031"
  clientId: ID;
  projectId: ID;
  status: InvoiceStatus;
  lineItems: LineItem[];
  taxRate: number;
  issueDate: string;
  dueDate: string;
  paidDate?: string;
}

export type ExpenseCategory = 'Materials' | 'Subcontractor' | 'Equipment' | 'Permits' | 'Fuel' | 'Other';
export const EXPENSE_CATEGORIES: ExpenseCategory[] = ['Materials', 'Subcontractor', 'Equipment', 'Permits', 'Fuel', 'Other'];
export interface Expense {
  id: ID;
  projectId: ID;
  category: ExpenseCategory;
  vendor: string;
  amount: number;
  date: string;
  note?: string;
}

export interface TimeEntry {
  id: ID;
  memberId: ID;
  projectId: ID;
  date: string;
  hours: number;
  note?: string;
}

/** Money paid to a crew member: wages for days worked, or an advance against future wages. */
export type WorkerPaymentKind = 'Wage' | 'Advance';
export interface WorkerPayment {
  id: ID;
  memberId: ID;
  date: string;
  amount: number;
  kind: WorkerPaymentKind;
  days?: number; // days covered by a wage payment, when the message says so
  note?: string;
}

export interface ProjectDocument {
  id: ID;
  projectId: ID;
  name: string;
  kind: 'Drawing' | 'Permit' | 'Contract' | 'Photo' | 'Other';
  uploadedAt: string;
  sizeKb: number;
  dataUrl?: string; // optional small inline file (kept under ~1 MB)
}

export interface Settings {
  companyName: string;
  currency: string; // ISO code, e.g. "USD"
  defaultTaxRate: number;
  workdayStart: string; // "07:00"
  workdayEnd: string; // "18:00"
  assistantUrl?: string; // chat assistant API, e.g. https://you-toche-assistant.hf.space
}

export interface DB {
  version: 1;
  settings: Settings;
  team: TeamMember[];
  clients: Client[];
  projects: Project[];
  bookings: Booking[];
  tasks: Task[];
  estimates: Estimate[];
  invoices: Invoice[];
  expenses: Expense[];
  timeEntries: TimeEntry[];
  workerPayments: WorkerPayment[];
  documents: ProjectDocument[];
}

export type Collection = Exclude<keyof DB, 'version' | 'settings'>;
export type ItemOf<C extends Collection> = DB[C][number];
