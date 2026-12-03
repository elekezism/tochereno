import { useEffect, useRef, useState } from 'react';
import { Download, Info, RotateCcw, Trash2, Upload } from 'lucide-react';
import { useStore } from '../data/store';
import { Card, ConfirmDialog, PageHeader, SelectField, TextField, useToast } from '../components/ui';
import { fmtMoney, today } from '../lib/format';
import { NumInput } from './biz/shared';
import AssistantSettings from '../assistant/AssistantSettings';
import SyncSettings from '../sync/SyncSettings';
import { useSync } from '../sync/SyncProvider';
import { CURRENCIES, downloadFile } from './biz/util';

export default function Settings() {
  const { db, updateSettings, exportJson, importJson, resetToSample, clearAll } = useStore();
  const toast = useToast();
  const { sheet } = useSync();
  const s = db.settings;
  const [f, setF] = useState({ ...s });
  const [tried, setTried] = useState(false);
  const [importError, setImportError] = useState('');
  const [pendingImport, setPendingImport] = useState<{ name: string; text: string } | null>(null);
  const [confirm, setConfirm] = useState<'reset' | 'clear' | null>(null);
  const fileRef = useRef<HTMLInputElement>(null);
  // Keep the form in step when settings change elsewhere (save, import, reset).
  useEffect(() => setF({ ...s }), [s]);

  const errors = {
    name: !f.companyName.trim(),
    tax: !(f.defaultTaxRate >= 0 && f.defaultTaxRate <= 100),
    hours: !f.workdayStart || !f.workdayEnd || f.workdayStart >= f.workdayEnd,
  };
  const bad = Object.values(errors).some(Boolean);
  const dirty = JSON.stringify(f) !== JSON.stringify(s);
  const currencies = CURRENCIES.includes(f.currency) ? CURRENCIES : [f.currency, ...CURRENCIES];

  const save = (e: React.FormEvent) => {
    e.preventDefault();
    setTried(true);
    if (bad) return;
    updateSettings({ ...f, companyName: f.companyName.trim() });
    toast('Settings saved');
  };

  const counts = [
    ['clients', db.clients.length],
    ['projects', db.projects.length],
    ['estimates', db.estimates.length],
    ['invoices', db.invoices.length],
    ['expenses', db.expenses.length],
    ['time entries', db.timeEntries.length],
    ['team members', db.team.length],
  ] as const;

  const onFile = (file: File | undefined) => {
    setImportError('');
    if (!file) return;
    const reader = new FileReader();
    reader.onerror = () => setImportError('Could not read that file.');
    reader.onload = () => {
      const text = String(reader.result ?? '');
      try {
        const parsed = JSON.parse(text);
        if (!parsed || parsed.version !== 1 || !Array.isArray(parsed.projects) || !parsed.settings) throw new Error('This file is not a TOCHE Ops backup.');
        setPendingImport({ name: file.name, text });
      } catch (err) {
        setImportError(err instanceof SyntaxError ? 'That file is not valid JSON.' : (err as Error).message);
      }
    };
    reader.readAsText(file);
    if (fileRef.current) fileRef.current.value = '';
  };

  return (
    <div>
      <PageHeader title="Settings" subtitle="Company details, defaults and your data" />
      <div className="grid cols-2" style={{ alignItems: 'start' }}>
        <Card title="Company" subtitle="Used on estimates, invoices and the header">
          <form className="form-grid" onSubmit={save} noValidate>
            <TextField label="Company name *" className="full" value={f.companyName} onChange={(e) => setF({ ...f, companyName: e.target.value })} />
            {tried && errors.name && <div className="error-text full">Enter your company name.</div>}
            <SelectField label="Currency" value={f.currency} onChange={(e) => setF({ ...f, currency: e.target.value })}>
              {currencies.map((c) => <option key={c} value={c}>{c}</option>)}
            </SelectField>
            <label className="field">
              <span>Default tax rate (%)</span>
              <NumInput value={f.defaultTaxRate} min={0} max={100} step="any" onValue={(n) => setF({ ...f, defaultTaxRate: n })} aria-label="Default tax rate" />
            </label>
            {tried && errors.tax && <div className="error-text full">Tax rate must be between 0 and 100.</div>}
            <TextField label="Workday starts" type="time" value={f.workdayStart} onChange={(e) => setF({ ...f, workdayStart: e.target.value })} />
            <TextField label="Workday ends" type="time" value={f.workdayEnd} onChange={(e) => setF({ ...f, workdayEnd: e.target.value })} />
            {tried && errors.hours && <div className="error-text full">The workday must end after it starts.</div>}
            <p className="hint full">Example price: {fmtMoney(1234.5, f.currency)} · new estimates and invoices start at {f.defaultTaxRate}% tax.</p>
            <div className="full row" style={{ justifyContent: 'flex-end' }}>
              <button type="button" className="btn ghost" disabled={!dirty} onClick={() => { setF({ ...s }); setTried(false); }}>Discard</button>
              <button type="submit" className="btn primary" disabled={!dirty}>Save changes</button>
            </div>
          </form>
        </Card>

        <div className="stack" style={{ gap: 14 }}>
          <SyncSettings />
          <AssistantSettings />
          <Card title="Your data" subtitle={counts.map(([k, n]) => `${n} ${k}`).join(' · ')}>
            <div className="note" style={{ marginBottom: 14 }}>
              <Info size={14} />
              <span>{sheet
                ? 'Kept in this browser and synced to your Google Sheet. A backup file is still a good idea now and then.'
                : 'Stored in this browser only. Connect Google Sheets above to use it on other devices, or export a backup regularly.'}</span>
            </div>
            <div className="row wrap">
              <button className="btn primary" onClick={() => { downloadFile(`toche-ops-backup-${today()}.json`, exportJson(), 'application/json'); toast('Backup downloaded'); }}>
                <Download size={14} /> Export backup
              </button>
              <button className="btn" onClick={() => fileRef.current?.click()}><Upload size={14} /> Import backup</button>
              <input ref={fileRef} type="file" accept="application/json,.json" hidden data-testid="import-file" onChange={(e) => onFile(e.target.files?.[0])} />
            </div>
            {importError && <p className="error-text" role="alert" style={{ marginTop: 10 }}>Import failed: {importError}</p>}
          </Card>

          <Card title="Reset" className="danger-zone" subtitle="These replace everything in this browser">
            <div className="row wrap">
              <button className="btn" onClick={() => setConfirm('reset')}><RotateCcw size={14} /> Reset to sample data</button>
              <button className="btn danger" onClick={() => setConfirm('clear')}><Trash2 size={14} /> Clear all data</button>
            </div>
          </Card>
        </div>
      </div>

      {pendingImport && (
        <ConfirmDialog
          title="Import backup?"
          confirmLabel="Replace my data"
          message={`Replace all data in this browser with “${pendingImport.name}”? Your current data will be overwritten — export a backup first if you might need it.`}
          onCancel={() => setPendingImport(null)}
          onConfirm={() => {
            try {
              importJson(pendingImport.text);
              toast('Backup imported');
            } catch (err) {
              setImportError((err as Error).message);
            }
            setPendingImport(null);
          }}
        />
      )}
      {confirm === 'reset' && (
        <ConfirmDialog
          title="Reset to sample data?"
          confirmLabel="Reset"
          message="All your clients, projects, estimates, invoices, costs, team and settings are replaced with the TOCHE Reno sample data."
          onCancel={() => setConfirm(null)}
          onConfirm={() => { resetToSample(); setConfirm(null); toast('Sample data restored'); }}
        />
      )}
      {confirm === 'clear' && (
        <ConfirmDialog
          title="Clear all data?"
          confirmLabel="Clear everything"
          message="Every client, project, booking, task, estimate, invoice, expense, time entry, document and team member is permanently deleted. Company settings are kept."
          onCancel={() => setConfirm(null)}
          onConfirm={() => { clearAll(); setConfirm(null); toast('All data cleared'); }}
        />
      )}
    </div>
  );
}
