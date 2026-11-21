import { useEffect, useRef, useState, type InputHTMLAttributes, type ReactNode } from 'react';
import { Link } from 'react-router-dom';
import { ArrowDownRight, ArrowLeft, ArrowUpRight, ChevronDown, ChevronUp, Plus, Trash2 } from 'lucide-react';
import type { LineItem } from '../../data/types';
import { uid } from '../../data/store';
import { EmptyState } from '../../components/ui';
import { Sparkline } from '../../components/charts';
import { fmtMoney, fmtNumber, lineItemsTotal } from '../../lib/format';
import '../../styles/biz.css';

// ---------- Animated numbers ----------
export function useCountUp(target: number, ms = 600): number {
  const [v, setV] = useState(target);
  const from = useRef(target);
  useEffect(() => {
    const reduce = typeof window !== 'undefined' && window.matchMedia?.('(prefers-reduced-motion: reduce)').matches;
    const a = from.current;
    if (reduce || a === target || !Number.isFinite(target)) {
      from.current = target;
      setV(target);
      return;
    }
    const start = performance.now();
    let raf = 0;
    const step = (t: number) => {
      const k = Math.min(1, (t - start) / ms);
      const e = 1 - Math.pow(1 - k, 3);
      const cur = a + (target - a) * e;
      from.current = cur;
      setV(k >= 1 ? target : cur);
      if (k < 1) raf = requestAnimationFrame(step);
    };
    raf = requestAnimationFrame(step);
    return () => cancelAnimationFrame(raf);
  }, [target, ms]);
  return v;
}

export function AnimatedNumber({ value, format }: { value: number; format: (n: number) => string }) {
  const v = useCountUp(value);
  return <>{format(v)}</>;
}

// ---------- KPI tile ----------
export function Kpi({ label, value, format, dark, delta, deltaLabel, foot, spark, invertDelta }: {
  label: ReactNode;
  value: number;
  format: (n: number) => string;
  dark?: boolean;
  delta?: number | null; // percent change
  deltaLabel?: string;
  foot?: ReactNode;
  spark?: number[];
  invertDelta?: boolean; // costs: up is bad
}) {
  const up = (delta ?? 0) >= 0;
  const good = invertDelta ? !up : up;
  return (
    <section className={`card kpi fade-in ${dark ? 'dark' : ''}`}>
      <div className="kpi-label">{label}</div>
      <div className="big-num kpi-num">
        <AnimatedNumber value={value} format={format} />
      </div>
      {delta !== undefined && delta !== null && Number.isFinite(delta) ? (
        <div className={`kpi-delta ${good ? 'good' : 'bad'}`}>
          {up ? <ArrowUpRight size={13} /> : <ArrowDownRight size={13} />}
          <b className="num">{fmtNumber(Math.abs(delta), Math.abs(delta) < 10 ? 1 : 0)}%</b>
          <span className="muted">{deltaLabel ?? 'vs previous'}</span>
        </div>
      ) : foot ? (
        <div className="kpi-delta muted">{foot}</div>
      ) : null}
      {spark && spark.length > 1 && (
        <div className="kpi-spark">
          <Sparkline values={spark} height={34} />
        </div>
      )}
    </section>
  );
}

export function deltaPct(cur: number, prev: number): number | null {
  if (!prev) return cur ? null : 0;
  return ((cur - prev) / Math.abs(prev)) * 100;
}

// ---------- Numeric input that tolerates empty / partial typing ----------
export function NumInput({ value, onValue, ...rest }: { value: number; onValue: (n: number) => void } & Omit<InputHTMLAttributes<HTMLInputElement>, 'value' | 'onChange'>) {
  const [s, setS] = useState(String(value));
  useEffect(() => {
    if ((parseFloat(s) || 0) !== value) setS(String(value));
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [value]);
  return (
    <input
      type="number"
      inputMode="decimal"
      className="input num"
      {...rest}
      value={s}
      onChange={(e) => {
        setS(e.target.value);
        const n = parseFloat(e.target.value);
        onValue(Number.isFinite(n) ? n : 0);
      }}
    />
  );
}

// ---------- Line item editor (estimates & invoices) ----------
const UNITS = ['ea', 'lot', 'hr', 'day', 'sq ft', 'ft', 'lin ft', 'cu yd', 'sheet', 'gal'];

export function newLineItem(): LineItem {
  return { id: uid('li'), description: '', qty: 1, unit: 'ea', unitPrice: 0 };
}

export function LineItemEditor({ items, onChange, currency, readOnly }: { items: LineItem[]; onChange: (items: LineItem[]) => void; currency: string; readOnly?: boolean }) {
  const set = (id: string, patch: Partial<LineItem>) => onChange(items.map((li) => (li.id === id ? { ...li, ...patch } : li)));
  const move = (i: number, dir: -1 | 1) => {
    const j = i + dir;
    if (j < 0 || j >= items.length) return;
    const next = items.slice();
    [next[i], next[j]] = [next[j]!, next[i]!];
    onChange(next);
  };
  return (
    <div className="li-editor">
      <div className="li-row li-head" aria-hidden>
        <span>Description</span>
        <span className="right">Qty</span>
        <span>Unit</span>
        <span className="right">Unit price</span>
        <span className="right">Amount</span>
        <span />
      </div>
      {items.length === 0 && <div className="li-empty muted small">No line items yet. Add the first one below.</div>}
      {items.map((li, i) => (
        <div className="li-row" key={li.id}>
          <input className="input li-desc" placeholder="Describe the work or material" value={li.description} disabled={readOnly} aria-label={`Line ${i + 1} description`} onChange={(e) => set(li.id, { description: e.target.value })} />
          <NumInput className="input num right li-qty" value={li.qty} min={0} step="any" disabled={readOnly} aria-label={`Line ${i + 1} quantity`} onValue={(n) => set(li.id, { qty: n })} />
          <input className="input li-unit" list="li-units" value={li.unit} disabled={readOnly} aria-label={`Line ${i + 1} unit`} onChange={(e) => set(li.id, { unit: e.target.value })} />
          <NumInput className="input num right li-price" value={li.unitPrice} min={0} step="any" disabled={readOnly} aria-label={`Line ${i + 1} unit price`} onValue={(n) => set(li.id, { unitPrice: n })} />
          <div className="li-amount num">{fmtMoney(li.qty * li.unitPrice, currency)}</div>
          <div className="li-actions">
            {!readOnly && (
              <>
                <button type="button" className="btn ghost icon" aria-label="Move up" disabled={i === 0} onClick={() => move(i, -1)}><ChevronUp size={14} /></button>
                <button type="button" className="btn ghost icon" aria-label="Move down" disabled={i === items.length - 1} onClick={() => move(i, 1)}><ChevronDown size={14} /></button>
                <button type="button" className="btn ghost icon danger" aria-label="Remove line" onClick={() => onChange(items.filter((x) => x.id !== li.id))}><Trash2 size={14} /></button>
              </>
            )}
          </div>
        </div>
      ))}
      <datalist id="li-units">{UNITS.map((u) => <option key={u} value={u} />)}</datalist>
      {!readOnly && (
        <button type="button" className="btn sm li-add" onClick={() => onChange([...items, newLineItem()])}>
          <Plus size={14} /> Add line
        </button>
      )}
    </div>
  );
}

export function TotalsBlock({ items, taxRate, currency, onTaxRate, readOnly }: { items: LineItem[]; taxRate: number; currency: string; onTaxRate?: (n: number) => void; readOnly?: boolean }) {
  const t = lineItemsTotal(items, taxRate);
  return (
    <dl className="totals">
      <dt>Subtotal</dt>
      <dd className="num">{fmtMoney(t.subtotal, currency)}</dd>
      <dt className="row" style={{ gap: 6 }}>
        Tax
        {onTaxRate && !readOnly ? (
          <span className="tax-input">
            <NumInput value={taxRate} min={0} max={100} step="any" aria-label="Tax rate percent" onValue={(n) => onTaxRate(Math.max(0, Math.min(100, n)))} />%
          </span>
        ) : (
          <span className="muted">{fmtNumber(taxRate, taxRate % 1 ? 3 : 0)}%</span>
        )}
      </dt>
      <dd className="num">{fmtMoney(t.tax, currency)}</dd>
      <dt className="grand">Total</dt>
      <dd className="grand num">
        <AnimatedNumber value={t.total} format={(n) => fmtMoney(n, currency)} />
      </dd>
    </dl>
  );
}

// ---------- Print layout (shown only when printing) ----------
export function PrintDoc({ kind, number, title, company, billTo, meta, items, taxRate, currency, footer }: {
  kind: string;
  number: string;
  title?: string;
  company: string;
  billTo: { name: string; company?: string; address?: string; email?: string; phone?: string } | undefined;
  meta: [string, string][];
  items: LineItem[];
  taxRate: number;
  currency: string;
  footer?: string;
}) {
  const t = lineItemsTotal(items, taxRate);
  return (
    <div className="print-only print-doc">
      <header className="pd-head">
        <div>
          <div className="pd-company">{company}</div>
          <div className="pd-kind">{kind}</div>
        </div>
        <div className="pd-number">
          <div>{number}</div>
          {meta.map(([k, v]) => (
            <div key={k} className="pd-meta"><span>{k}</span> {v}</div>
          ))}
        </div>
      </header>
      <section className="pd-to">
        <div className="pd-label">Prepared for</div>
        {billTo ? (
          <>
            <div><b>{billTo.name}</b></div>
            {billTo.company && <div>{billTo.company}</div>}
            {billTo.address && <div>{billTo.address}</div>}
            {(billTo.email || billTo.phone) && <div>{[billTo.email, billTo.phone].filter(Boolean).join(' · ')}</div>}
          </>
        ) : (
          <div>—</div>
        )}
        {title && <div className="pd-title">{title}</div>}
      </section>
      <table className="pd-table">
        <thead>
          <tr><th>Description</th><th className="r">Qty</th><th>Unit</th><th className="r">Unit price</th><th className="r">Amount</th></tr>
        </thead>
        <tbody>
          {items.map((li) => (
            <tr key={li.id}>
              <td>{li.description || '—'}</td>
              <td className="r">{fmtNumber(li.qty, li.qty % 1 ? 2 : 0)}</td>
              <td>{li.unit}</td>
              <td className="r">{fmtMoney(li.unitPrice, currency)}</td>
              <td className="r">{fmtMoney(li.qty * li.unitPrice, currency)}</td>
            </tr>
          ))}
        </tbody>
      </table>
      <dl className="pd-totals">
        <dt>Subtotal</dt><dd>{fmtMoney(t.subtotal, currency)}</dd>
        <dt>Tax ({fmtNumber(taxRate, taxRate % 1 ? 3 : 0)}%)</dt><dd>{fmtMoney(t.tax, currency)}</dd>
        <dt className="g">Total</dt><dd className="g">{fmtMoney(t.total, currency)}</dd>
      </dl>
      {footer && <p className="pd-foot">{footer}</p>}
    </div>
  );
}

// ---------- Small pieces ----------
export function BackLink({ to, label }: { to: string; label: string }) {
  return (
    <Link to={to} className="btn ghost sm back-link no-print">
      <ArrowLeft size={14} /> {label}
    </Link>
  );
}

export function NotFound({ what, to, label }: { what: string; to: string; label: string }) {
  return (
    <div className="card fade-in">
      <EmptyState title={`${what} not found`} hint="It may have been deleted, or the link is wrong." action={<Link className="btn primary" to={to}>{label}</Link>} />
    </div>
  );
}

export function FilterPills<T extends string>({ value, options, onChange }: { value: T; options: { value: T; label: string; count?: number }[]; onChange: (v: T) => void }) {
  return (
    <div className="pills" role="tablist">
      {options.map((o) => (
        <button key={o.value} type="button" role="tab" aria-selected={o.value === value} className={o.value === value ? 'on' : ''} onClick={() => onChange(o.value)}>
          {o.label}
          {o.count !== undefined && <span className="pill-count">{o.count}</span>}
        </button>
      ))}
    </div>
  );
}
