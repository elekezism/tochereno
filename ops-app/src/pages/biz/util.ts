import type { DB, Invoice, InvoiceStatus, LineItem } from '../../data/types';
import { lineItemsSubtotal, today } from '../../lib/format';

// Business helpers shared by the money pages (estimates, invoices, costs, reports).

/** Next document number from the highest existing one, e.g. EST-1043 / INV-2034. */
export function nextNumber(prefix: string, existing: string[], firstNumber: number): string {
  let max = firstNumber - 1;
  for (const s of existing) {
    const m = /(\d+)\s*$/.exec(s);
    if (m) max = Math.max(max, Number(m[1]));
  }
  return `${prefix}-${String(max + 1).padStart(4, '0')}`;
}

/** Sent invoices past their due date are shown as Overdue even before the status is synced. */
export function invoiceStatus(inv: Invoice, on: string = today()): InvoiceStatus {
  return inv.status === 'Sent' && inv.dueDate < on ? 'Overdue' : inv.status;
}

export function invoiceTotal(inv: { lineItems: LineItem[]; taxRate: number }): number {
  const sub = lineItemsSubtotal(inv.lineItems);
  return sub + Math.round(sub * inv.taxRate) / 100;
}

export function isOpenInvoice(inv: Invoice): boolean {
  return inv.status === 'Sent' || inv.status === 'Overdue';
}

/** Labour cost of a set of time entries using each member's hourly rate. */
export function labourCost(db: DB, entries: DB['timeEntries']): number {
  const rate = new Map(db.team.map((m) => [m.id, m.hourlyRate]));
  return entries.reduce((s, e) => s + e.hours * (rate.get(e.memberId) ?? 0), 0);
}

export function downloadFile(filename: string, content: string, mime = 'text/plain') {
  const blob = new Blob([content], { type: `${mime};charset=utf-8` });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export function toCsv(rows: (string | number)[][]): string {
  return rows
    .map((r) =>
      r
        .map((c) => {
          const s = String(c);
          return /[",\n]/.test(s) ? `"${s.replace(/"/g, '""')}"` : s;
        })
        .join(','),
    )
    .join('\n');
}

export function pct(n: number, d: number): number {
  return d ? (n / d) * 100 : 0;
}

export const CURRENCIES = ['USD', 'CAD', 'EUR', 'GBP', 'AUD', 'NZD', 'CHF', 'JPY', 'MXN', 'BRL', 'INR', 'ZAR', 'SEK', 'NOK', 'DKK', 'SGD', 'AED'];
