import { createContext, useCallback, useContext, useEffect, useState, type ReactNode, type InputHTMLAttributes, type SelectHTMLAttributes, type TextareaHTMLAttributes } from 'react';
import { X, Inbox } from 'lucide-react';
import { useLookup } from '../data/store';

// Shared UI building blocks. Use these instead of one-off markup so every page
// looks the same. Class names live in src/styles/global.css.

export function PageHeader({ title, subtitle, actions }: { title: string; subtitle?: ReactNode; actions?: ReactNode }) {
  return (
    <div className="page-head fade-in">
      <div>
        <h1>{title}</h1>
        {subtitle && <p className="muted">{subtitle}</p>}
      </div>
      {actions && <div className="page-actions">{actions}</div>}
    </div>
  );
}

export function Card({ title, subtitle, action, dark, flat, className = '', children, style }: { title?: ReactNode; subtitle?: ReactNode; action?: ReactNode; dark?: boolean; flat?: boolean; className?: string; children?: ReactNode; style?: React.CSSProperties }) {
  return (
    <section className={`card ${dark ? 'dark' : ''} ${flat ? 'flat' : ''} fade-in ${className}`} style={style}>
      {(title || action) && (
        <div className="card-head">
          <div className="grow">
            {title && <h2>{title}</h2>}
            {subtitle && <p>{subtitle}</p>}
          </div>
          {action}
        </div>
      )}
      {children}
    </section>
  );
}

export function Badge({ tone, children }: { tone?: 'good' | 'warn' | 'bad' | 'dark'; children: ReactNode }) {
  return <span className={`badge ${tone ?? ''}`}>{children}</span>;
}

export function Progress({ value, accent }: { value: number; accent?: boolean }) {
  return (
    <div className={`progress ${accent ? 'accent' : ''}`} role="progressbar" aria-valuenow={Math.round(value)} aria-valuemin={0} aria-valuemax={100}>
      <span style={{ width: `${Math.max(0, Math.min(100, value))}%` }} />
    </div>
  );
}

export function Avatar({ initials, title, large }: { initials: string; title?: string; large?: boolean }) {
  return (
    <span className={`avatar ${large ? 'lg' : ''}`} title={title}>
      {initials}
    </span>
  );
}

export function MemberAvatar({ id, large }: { id?: string; large?: boolean }) {
  const member = useLookup('team')(id);
  if (!member) return <Avatar initials="?" title="Unassigned" large={large} />;
  return <Avatar initials={member.initials} title={member.name} large={large} />;
}

export function EmptyState({ icon, title, hint, action }: { icon?: ReactNode; title: string; hint?: string; action?: ReactNode }) {
  return (
    <div className="empty">
      {icon ?? <Inbox size={28} />}
      <div style={{ fontWeight: 600, color: 'var(--ink)' }}>{title}</div>
      {hint && <div className="small" style={{ marginTop: 4 }}>{hint}</div>}
      {action && <div style={{ marginTop: 12 }}>{action}</div>}
    </div>
  );
}

export function Modal({ title, onClose, children, footer, wide }: { title: string; onClose: () => void; children: ReactNode; footer?: ReactNode; wide?: boolean }) {
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && onClose();
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [onClose]);
  return (
    <div className="modal-backdrop" onMouseDown={(e) => e.target === e.currentTarget && onClose()}>
      <div className={`modal ${wide ? 'wide' : ''}`} role="dialog" aria-modal="true" aria-label={title}>
        <div className="modal-head">
          <h2 style={{ fontSize: 18 }}>{title}</h2>
          <button className="btn ghost icon" onClick={onClose} aria-label="Close">
            <X size={16} />
          </button>
        </div>
        {children}
        {footer && <div className="modal-foot">{footer}</div>}
      </div>
    </div>
  );
}

export function ConfirmDialog({ title, message, confirmLabel = 'Delete', onConfirm, onCancel }: { title: string; message: ReactNode; confirmLabel?: string; onConfirm: () => void; onCancel: () => void }) {
  return (
    <Modal
      title={title}
      onClose={onCancel}
      footer={
        <>
          <button className="btn" onClick={onCancel}>Cancel</button>
          <button className="btn primary" onClick={onConfirm}>{confirmLabel}</button>
        </>
      }
    >
      <p className="muted">{message}</p>
    </Modal>
  );
}

type FieldProps = { label: string; className?: string };
export function TextField({ label, className, ...rest }: FieldProps & InputHTMLAttributes<HTMLInputElement>) {
  return (
    <label className={`field ${className ?? ''}`}>
      <span>{label}</span>
      <input className="input" {...rest} />
    </label>
  );
}
export function SelectField({ label, className, children, ...rest }: FieldProps & SelectHTMLAttributes<HTMLSelectElement>) {
  return (
    <label className={`field ${className ?? ''}`}>
      <span>{label}</span>
      <select className="select" {...rest}>{children}</select>
    </label>
  );
}
export function TextAreaField({ label, className, ...rest }: FieldProps & TextareaHTMLAttributes<HTMLTextAreaElement>) {
  return (
    <label className={`field ${className ?? ''}`}>
      <span>{label}</span>
      <textarea className="textarea" {...rest} />
    </label>
  );
}

export function Segmented<T extends string>({ value, options, onChange }: { value: T; options: { value: T; label: ReactNode }[]; onChange: (v: T) => void }) {
  return (
    <div className="seg" role="tablist">
      {options.map((o) => (
        <button key={o.value} role="tab" aria-selected={o.value === value} className={o.value === value ? 'on' : ''} onClick={() => onChange(o.value)}>
          {o.label}
        </button>
      ))}
    </div>
  );
}

// ---------- Toasts ----------
const ToastCtx = createContext<(msg: string) => void>(() => {});
export function ToastProvider({ children }: { children: ReactNode }) {
  const [items, setItems] = useState<{ id: number; msg: string }[]>([]);
  const push = useCallback((msg: string) => {
    const id = Date.now() + Math.random();
    setItems((x) => [...x, { id, msg }]);
    setTimeout(() => setItems((x) => x.filter((i) => i.id !== id)), 2600);
  }, []);
  return (
    <ToastCtx.Provider value={push}>
      {children}
      <div className="toast-wrap" aria-live="polite">
        {items.map((i) => (
          <div className="toast" key={i.id}>{i.msg}</div>
        ))}
      </div>
    </ToastCtx.Provider>
  );
}
export const useToast = () => useContext(ToastCtx);

// Status → badge tone helpers used across pages.
export function stageTone(stage: string): 'good' | 'warn' | 'bad' | 'dark' | undefined {
  if (stage === 'Complete' || stage === 'Paid' || stage === 'Accepted') return 'good';
  if (stage === 'In progress') return 'dark';
  if (stage === 'Punch list' || stage === 'Sent' || stage === 'Estimating') return 'warn';
  if (stage === 'Overdue' || stage === 'Declined') return 'bad';
  return undefined;
}
