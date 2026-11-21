import { useState } from 'react';
import { Link, useNavigate, useParams } from 'react-router-dom';
import { Check, FolderPlus, Printer, Receipt, RotateCcw, Send, Trash2, X } from 'lucide-react';
import { useLookup, useStore } from '../data/store';
import type { Estimate } from '../data/types';
import { Badge, Card, ConfirmDialog, Modal, SelectField, TextField, stageTone, useToast } from '../components/ui';
import { addDays, daysBetween, fmtDate, fmtLongDate, fmtMoney, lineItemsTotal, today } from '../lib/format';
import { AnimatedNumber, BackLink, LineItemEditor, NotFound, NumInput, PrintDoc, TotalsBlock } from './biz/shared';
import { nextNumber } from './biz/util';

export default function EstimateDetail() {
  const { id } = useParams();
  const { db, update, remove, create } = useStore();
  const clientOf = useLookup('clients');
  const projectOf = useLookup('projects');
  const navigate = useNavigate();
  const toast = useToast();
  const [confirmDelete, setConfirmDelete] = useState(false);
  const [invoicing, setInvoicing] = useState(false);
  const est = db.estimates.find((e) => e.id === id);
  if (!est) return <NotFound what="Estimate" to="/estimates" label="Back to estimates" />;

  const cur = db.settings.currency;
  const client = clientOf(est.clientId);
  const project = projectOf(est.projectId);
  const totals = lineItemsTotal(est.lineItems, est.taxRate);
  const set = (patch: Partial<Estimate>) => update('estimates', est.id, patch);
  const t = today();
  const daysLeft = daysBetween(t, est.validUntil);
  const editable = est.status === 'Draft' || est.status === 'Sent';
  const relatedInvoices = est.projectId ? db.invoices.filter((i) => i.projectId === est.projectId) : [];

  const ready = () => {
    if (!est.lineItems.some((li) => li.description.trim() && li.qty * li.unitPrice > 0)) {
      toast('Add at least one priced line item first');
      return false;
    }
    return true;
  };
  const setStatus = (status: Estimate['status'], msg: string) => {
    set({ status });
    toast(msg);
  };

  const convert = () => {
    const managerId = db.team.find((m) => m.active)?.id ?? db.team[0]?.id ?? '';
    const p = create('projects', {
      name: est.title || `Project for ${client?.name ?? 'client'}`,
      clientId: est.clientId,
      address: client?.address ?? '',
      type: 'Renovation',
      stage: 'Scheduled',
      startDate: addDays(t, 7),
      endDate: addDays(t, 37),
      contractValue: totals.subtotal,
      budget: Math.round(totals.subtotal * 0.72),
      progress: 0,
      managerId,
      notes: `Created from estimate ${est.number}.`,
      createdAt: t,
    });
    set({ projectId: p.id });
    toast(`Project “${p.name}” created`);
  };

  const steps = ['Draft', 'Sent', est.status === 'Declined' ? 'Declined' : 'Accepted'];
  const stepIdx = est.status === 'Draft' ? 0 : est.status === 'Sent' ? 1 : 2;

  return (
    <div>
      <div className="no-print">
        <BackLink to="/estimates" label="Estimates" />
        <div className="page-head fade-in">
          <div className="grow">
            <div className="row wrap" style={{ gap: 10 }}>
              <h1 style={{ overflowWrap: "anywhere" }}>{est.title || 'Untitled estimate'}</h1>
              <Badge tone={stageTone(est.status)}>{est.status}</Badge>
            </div>
            <p className="muted">
              {est.number} · {client ? <Link to={`/clients/${client.id}`}>{client.name}</Link> : 'Unknown client'} · created {fmtDate(est.createdAt, { day: 'numeric', month: 'short', year: 'numeric' })}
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
          <Card title="Line items" subtitle={editable ? 'Changes save automatically' : `Locked while ${est.status.toLowerCase()} — reopen to edit`}>
            <LineItemEditor items={est.lineItems} onChange={(lineItems) => set({ lineItems })} currency={cur} readOnly={!editable} />
            <TotalsBlock items={est.lineItems} taxRate={est.taxRate} currency={cur} onTaxRate={(taxRate) => set({ taxRate })} readOnly={!editable} />
          </Card>
          <Card title="Details">
            <div className="form-grid">
              <TextField label="Title" className="full" value={est.title} onChange={(e) => set({ title: e.target.value })} />
              <SelectField label="Client" value={est.clientId} onChange={(e) => set({ clientId: e.target.value, projectId: undefined })}>
                {db.clients.map((c) => <option key={c.id} value={c.id}>{c.name}</option>)}
              </SelectField>
              <SelectField label="Project" value={est.projectId ?? ''} onChange={(e) => set({ projectId: e.target.value || undefined })}>
                <option value="">No project</option>
                {db.projects.filter((p) => p.clientId === est.clientId).map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
              </SelectField>
              <TextField label="Created" type="date" value={est.createdAt} onChange={(e) => e.target.value && set({ createdAt: e.target.value })} />
              <TextField label="Valid until" type="date" value={est.validUntil} onChange={(e) => e.target.value && set({ validUntil: e.target.value })} />
            </div>
          </Card>
        </div>

        <div className="doc-side">
          <Card dark>
            <div className="spread">
              <span className="muted small">Estimate total</span>
              <span className="muted small num">{est.number}</span>
            </div>
            <div className="doc-total" style={{ marginTop: 10 }}>
              <AnimatedNumber value={totals.total} format={(n) => fmtMoney(n, cur)} />
            </div>
            <dl className="doc-sumrows">
              <dt>Subtotal</dt><dd>{fmtMoney(totals.subtotal, cur)}</dd>
              <dt>Tax {est.taxRate}%</dt><dd>{fmtMoney(totals.tax, cur)}</dd>
              <dt>Lines</dt><dd>{est.lineItems.length}</dd>
              <dt>Valid until</dt>
              <dd>
                {fmtDate(est.validUntil)}{' '}
                {est.status !== 'Accepted' && est.status !== 'Declined' && (
                  <span style={{ color: daysLeft < 0 ? '#f08b7e' : 'var(--accent)' }}>· {daysLeft < 0 ? `expired ${-daysLeft}d ago` : `${daysLeft}d left`}</span>
                )}
              </dd>
            </dl>
          </Card>

          <Card title="Status">
            <div className="steps" aria-hidden>
              {steps.map((s, i) => (
                <span key={s} className={i <= stepIdx ? (i === 2 && est.status === 'Declined' ? 'bad' : i === 2 ? 'gold' : 'on') : ''} />
              ))}
            </div>
            <div className="steps-labels">{steps.map((s) => <span key={s}>{s}</span>)}</div>
            <div className="action-stack">
              {est.status === 'Draft' && (
                <button className="btn primary" onClick={() => ready() && setStatus('Sent', `${est.number} marked as sent`)}><Send size={14} /> Mark sent</button>
              )}
              {(est.status === 'Draft' || est.status === 'Sent') && (
                <div className="row">
                  <button className="btn grow" onClick={() => ready() && setStatus('Accepted', `${est.number} accepted`)}><Check size={14} /> Accepted</button>
                  <button className="btn grow" onClick={() => setStatus('Declined', `${est.number} declined`)}><X size={14} /> Declined</button>
                </div>
              )}
              {est.status === 'Accepted' && !est.projectId && (
                <>
                  <button className="btn primary" onClick={convert}><FolderPlus size={14} /> Convert to project</button>
                  <p className="hint">Creates a Scheduled project worth {fmtMoney(totals.subtotal, cur)} with a {fmtMoney(Math.round(totals.subtotal * 0.72), cur)} cost budget (72%).</p>
                </>
              )}
              {est.status === 'Accepted' && project && (
                <Link to={`/projects/${project.id}`} className="list-item" style={{ borderBottom: 0, padding: '4px 0' }}>
                  <div className="grow">
                    <div className="small muted">Project</div>
                    <b className="ellipsis" style={{ display: 'block' }}>{project.name}</b>
                  </div>
                  <Badge tone={stageTone(project.stage)}>{project.stage}</Badge>
                </Link>
              )}
              {est.status === 'Accepted' && (
                <>
                  <button className={`btn ${est.projectId ? 'primary' : ''}`} disabled={!est.projectId} onClick={() => setInvoicing(true)}><Receipt size={14} /> Create invoice</button>
                  {!est.projectId && <p className="hint">Convert to a project first — invoices belong to a project.</p>}
                </>
              )}
              {est.status === 'Sent' && <button className="btn ghost" onClick={() => setStatus('Draft', 'Moved back to draft')}><RotateCcw size={14} /> Back to draft</button>}
              {(est.status === 'Accepted' || est.status === 'Declined') && (
                <button className="btn ghost" onClick={() => setStatus('Sent', 'Reopened as sent')}><RotateCcw size={14} /> Reopen</button>
              )}
            </div>
          </Card>

          {relatedInvoices.length > 0 && (
            <Card title="Invoices on this project">
              <div className="list mini-list">
                {relatedInvoices.map((i) => (
                  <Link key={i.id} to={`/invoices/${i.id}`} className="list-item">
                    <span className="num small muted">{i.number}</span>
                    <span className="grow ellipsis small">{i.lineItems[0]?.description ?? ''}</span>
                    <Badge tone={stageTone(i.status)}>{i.status}</Badge>
                  </Link>
                ))}
              </div>
            </Card>
          )}
        </div>
      </div>

      <PrintDoc
        kind="Estimate"
        number={est.number}
        title={est.title}
        company={db.settings.companyName}
        billTo={client}
        meta={[['Date', fmtLongDate(est.createdAt)], ['Valid until', fmtLongDate(est.validUntil)]]}
        items={est.lineItems}
        taxRate={est.taxRate}
        currency={cur}
        footer={`This estimate is valid until ${fmtLongDate(est.validUntil)}. Prices in ${cur}. Thank you for considering ${db.settings.companyName}.`}
      />

      {confirmDelete && (
        <ConfirmDialog
          title={`Delete ${est.number}?`}
          message="The estimate and its line items are removed permanently. Any project created from it is kept."
          onCancel={() => setConfirmDelete(false)}
          onConfirm={() => {
            remove('estimates', est.id);
            toast(`${est.number} deleted`);
            navigate('/estimates');
          }}
        />
      )}
      {invoicing && est.projectId && (
        <DepositModal
          subtotal={totals.subtotal}
          currency={cur}
          onClose={() => setInvoicing(false)}
          onCreate={(pct) => {
            const inv = create('invoices', {
              number: nextNumber('INV', db.invoices.map((i) => i.number), 2001),
              clientId: est.clientId,
              projectId: est.projectId!,
              status: 'Draft',
              lineItems: [{ id: `li_${Date.now().toString(36)}`, description: `${est.title} – ${pct === 100 ? 'full amount' : `deposit ${pct}%`} (${est.number})`, qty: 1, unit: 'lot', unitPrice: Math.round(totals.subtotal * pct) / 100 }],
              taxRate: est.taxRate,
              issueDate: t,
              dueDate: addDays(t, 14),
            });
            toast(`${inv.number} drafted`);
            navigate(`/invoices/${inv.id}`);
          }}
        />
      )}
    </div>
  );
}

function DepositModal({ subtotal, currency, onClose, onCreate }: { subtotal: number; currency: string; onClose: () => void; onCreate: (pct: number) => void }) {
  const [pct, setPct] = useState(30);
  const ok = pct > 0 && pct <= 100;
  return (
    <Modal
      title="Create invoice"
      onClose={onClose}
      footer={
        <>
          <button className="btn" onClick={onClose}>Cancel</button>
          <button className="btn primary" disabled={!ok} onClick={() => onCreate(pct)}>Create draft invoice</button>
        </>
      }
    >
      <p className="muted small" style={{ marginBottom: 14 }}>Bill a deposit or progress share of the estimate. You can edit the invoice afterwards.</p>
      <div className="row wrap" style={{ marginBottom: 14 }}>
        {[10, 25, 30, 50, 100].map((p) => (
          <button key={p} className={`btn sm ${pct === p ? 'primary' : ''}`} onClick={() => setPct(p)}>{p === 100 ? 'Full' : `${p}%`}</button>
        ))}
      </div>
      <label className="field">
        <span>Deposit %</span>
        <NumInput value={pct} min={1} max={100} step="any" onValue={setPct} aria-label="Deposit percent" />
      </label>
      {!ok && <div className="error-text" style={{ marginTop: 6 }}>Enter a percentage between 1 and 100.</div>}
      <div className="spread" style={{ marginTop: 16 }}>
        <span className="muted">Invoice amount (before tax)</span>
        <b className="num" style={{ fontSize: 18 }}>{fmtMoney(ok ? Math.round(subtotal * pct) / 100 : 0, currency)}</b>
      </div>
    </Modal>
  );
}
