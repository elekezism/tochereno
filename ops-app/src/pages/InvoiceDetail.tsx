import { useState } from 'react';
import { Link, useNavigate, useParams } from 'react-router-dom';
import { AlertTriangle, CheckCircle2, Printer, RotateCcw, Send, Trash2 } from 'lucide-react';
import { useLookup, useStore } from '../data/store';
import type { Invoice } from '../data/types';
import { Badge, Card, ConfirmDialog, SelectField, TextField, stageTone, useToast } from '../components/ui';
import { addDays, daysBetween, fmtDate, fmtLongDate, fmtMoney, lineItemsTotal, today } from '../lib/format';
import { AnimatedNumber, BackLink, LineItemEditor, NotFound, PrintDoc, TotalsBlock } from './biz/shared';
import { invoiceStatus } from './biz/util';

export default function InvoiceDetail() {
  const { id } = useParams();
  const { db, update, remove } = useStore();
  const clientOf = useLookup('clients');
  const projectOf = useLookup('projects');
  const navigate = useNavigate();
  const toast = useToast();
  const [confirmDelete, setConfirmDelete] = useState(false);
  const inv = db.invoices.find((i) => i.id === id);
  if (!inv) return <NotFound what="Invoice" to="/invoices" label="Back to invoices" />;

  const cur = db.settings.currency;
  const t = today();
  const client = clientOf(inv.clientId);
  const project = projectOf(inv.projectId);
  const status = invoiceStatus(inv, t);
  const totals = lineItemsTotal(inv.lineItems, inv.taxRate);
  const set = (patch: Partial<Invoice>) => update('invoices', inv.id, patch);
  const editable = inv.status === 'Draft';
  const dueIn = daysBetween(t, inv.dueDate);

  const ready = () => {
    if (!inv.lineItems.some((li) => li.description.trim() && li.qty * li.unitPrice > 0)) {
      toast('Add at least one priced line item first');
      return false;
    }
    return true;
  };

  const steps: [string, boolean][] = [['Draft', true], ['Sent', inv.status !== 'Draft'], ['Paid', inv.status === 'Paid']];

  return (
    <div>
      <div className="no-print">
        <BackLink to="/invoices" label="Invoices" />
        <div className="page-head fade-in">
          <div className="grow">
            <div className="row wrap" style={{ gap: 10 }}>
              <h1>{inv.number}</h1>
              <Badge tone={stageTone(status)}>{status}</Badge>
            </div>
            <p className="muted">
              {client ? <Link to={`/clients/${client.id}`}>{client.name}</Link> : 'Unknown client'}
              {' · '}
              {project ? <Link to={`/projects/${project.id}`}>{project.name}</Link> : 'No project'}
            </p>
          </div>
          <div className="page-actions">
            <button className="btn" onClick={() => window.print()}><Printer size={15} /> Print</button>
            <button className="btn danger" onClick={() => setConfirmDelete(true)}><Trash2 size={15} /> Delete</button>
          </div>
        </div>
      </div>

      <div className="doc-layout screen-only">
        <div className="doc-main">
          <Card title="Line items" subtitle={editable ? 'Changes save automatically' : 'Locked once sent — move back to draft to edit'}>
            <LineItemEditor items={inv.lineItems} onChange={(lineItems) => set({ lineItems })} currency={cur} readOnly={!editable} />
            <TotalsBlock items={inv.lineItems} taxRate={inv.taxRate} currency={cur} onTaxRate={(taxRate) => set({ taxRate })} readOnly={!editable} />
          </Card>
          <Card title="Details">
            <div className="form-grid">
              <SelectField label="Client" value={inv.clientId} disabled={!editable} onChange={(e) => {
                const p = db.projects.find((x) => x.clientId === e.target.value);
                if (!p) { toast('That client has no projects yet'); return; }
                set({ clientId: e.target.value, projectId: p.id });
              }}>
                {db.clients.map((c) => <option key={c.id} value={c.id}>{c.name}</option>)}
              </SelectField>
              <SelectField label="Project" value={inv.projectId} disabled={!editable} onChange={(e) => set({ projectId: e.target.value })}>
                {db.projects.filter((p) => p.clientId === inv.clientId).map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
              </SelectField>
              <TextField label="Issue date" type="date" value={inv.issueDate} onChange={(e) => e.target.value && set({ issueDate: e.target.value })} />
              <TextField label="Due date" type="date" value={inv.dueDate} min={inv.issueDate} onChange={(e) => e.target.value && set({ dueDate: e.target.value })} />
              <div className="full row wrap">
                <span className="small muted">Terms:</span>
                {[7, 14, 30, 45].map((d) => (
                  <button key={d} type="button" className={`btn sm ${daysBetween(inv.issueDate, inv.dueDate) === d ? 'primary' : ''}`} onClick={() => set({ dueDate: addDays(inv.issueDate, d) })}>Net {d}</button>
                ))}
              </div>
              {inv.status === 'Paid' && (
                <TextField label="Paid on" type="date" value={inv.paidDate ?? ''} onChange={(e) => e.target.value && set({ paidDate: e.target.value })} />
              )}
            </div>
          </Card>
        </div>

        <div className="doc-side">
          <Card dark>
            <div className="spread">
              <span className="muted small">{inv.status === 'Paid' ? 'Paid' : 'Amount due'}</span>
              <span className="muted small num">{inv.number}</span>
            </div>
            <div className="doc-total" style={{ marginTop: 10 }}>
              <AnimatedNumber value={totals.total} format={(n) => fmtMoney(n, cur)} />
            </div>
            <dl className="doc-sumrows">
              <dt>Subtotal</dt><dd>{fmtMoney(totals.subtotal, cur)}</dd>
              <dt>Tax {inv.taxRate}%</dt><dd>{fmtMoney(totals.tax, cur)}</dd>
              <dt>Issued</dt><dd>{fmtDate(inv.issueDate)}</dd>
              <dt>Due</dt>
              <dd>
                {fmtDate(inv.dueDate)}{' '}
                {inv.status !== 'Paid' && inv.status !== 'Draft' && (
                  <span style={{ color: dueIn < 0 ? '#f08b7e' : 'var(--accent)' }}>· {dueIn < 0 ? `${-dueIn}d late` : dueIn === 0 ? 'today' : `in ${dueIn}d`}</span>
                )}
              </dd>
              {inv.status === 'Paid' && (<><dt>Paid</dt><dd>{fmtDate(inv.paidDate)}</dd></>)}
            </dl>
          </Card>

          <Card title="Status">
            <div className="steps" aria-hidden>
              {steps.map(([s, on], i) => <span key={s} className={on ? (i === 2 ? 'gold' : status === 'Overdue' && i === 1 ? 'bad' : 'on') : ''} />)}
            </div>
            <div className="steps-labels">{steps.map(([s]) => <span key={s}>{s === 'Sent' && status === 'Overdue' ? 'Overdue' : s}</span>)}</div>
            {status === 'Overdue' && inv.status === 'Sent' && (
              <div className="note" style={{ marginBottom: 10 }}>
                <AlertTriangle size={14} style={{ color: 'var(--warn)' }} />
                <span className="grow">Past due date — shown as overdue.</span>
                <button className="btn sm" onClick={() => { set({ status: 'Overdue' }); toast('Marked overdue'); }}>Mark overdue</button>
              </div>
            )}
            <div className="action-stack">
              {inv.status === 'Draft' && (
                <button className="btn primary" onClick={() => { if (ready()) { set({ status: 'Sent' }); toast(`${inv.number} marked as sent`); } }}><Send size={14} /> Mark sent</button>
              )}
              {(inv.status === 'Sent' || inv.status === 'Overdue') && (
                <>
                  <button className="btn primary" onClick={() => { set({ status: 'Paid', paidDate: t }); toast(`${inv.number} marked paid`); }}><CheckCircle2 size={14} /> Mark paid</button>
                  <button className="btn ghost" onClick={() => { set({ status: 'Draft' }); toast('Moved back to draft'); }}><RotateCcw size={14} /> Back to draft</button>
                </>
              )}
              {inv.status === 'Paid' && (
                <button className="btn" onClick={() => { set({ status: inv.dueDate < t ? 'Overdue' : 'Sent', paidDate: undefined }); toast('Payment reverted'); }}><RotateCcw size={14} /> Revert to unpaid</button>
              )}
            </div>
          </Card>
        </div>
      </div>

      <PrintDoc
        kind="Invoice"
        number={inv.number}
        title={project?.name}
        company={db.settings.companyName}
        billTo={client}
        meta={[['Issued', fmtLongDate(inv.issueDate)], ['Due', fmtLongDate(inv.dueDate)], ...(inv.status === 'Paid' && inv.paidDate ? ([['Paid', fmtLongDate(inv.paidDate)]] as [string, string][]) : [])]}
        items={inv.lineItems}
        taxRate={inv.taxRate}
        currency={cur}
        footer={inv.status === 'Paid' ? `Paid in full — thank you for choosing ${db.settings.companyName}.` : `Payment due by ${fmtLongDate(inv.dueDate)}. Please quote ${inv.number} with your payment.`}
      />

      {confirmDelete && (
        <ConfirmDialog
          title={`Delete ${inv.number}?`}
          message={inv.status === 'Paid' ? 'This invoice is paid — deleting it removes the payment from Reports too. This cannot be undone.' : 'The invoice is removed permanently. This cannot be undone.'}
          onCancel={() => setConfirmDelete(false)}
          onConfirm={() => {
            remove('invoices', inv.id);
            toast(`${inv.number} deleted`);
            navigate('/invoices');
          }}
        />
      )}
    </div>
  );
}
