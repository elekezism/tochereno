import { useEffect, useRef, useState } from 'react';
import { Link } from 'react-router-dom';
import { Check, MessageSquare, Send, Sparkles, X } from 'lucide-react';
import { useStore } from '../data/store';
import { askAssistant, assistantUrlOf } from './client';
import { buildSteps, expandExpenseList, groundActions, HELP, type Step } from './plan';
import '../styles/assistant.css';

type StepState = Step & { values: Record<string, string>; status: 'pending' | 'done' | 'skipped'; result?: { text: string; link?: string }; failure?: string };
type Msg = { id: number; from: 'me' | 'bot'; text?: string; steps?: StepState[]; error?: boolean };

const HISTORY_KEY = 'toche-ops.assistant.history';
let nextId = 1;

function loadHistory(): Msg[] {
  try {
    const raw = sessionStorage.getItem(HISTORY_KEY);
    if (raw) {
      const list = JSON.parse(raw) as Msg[];
      // Pending confirmations can't be revived (their apply functions are gone): show them as text.
      return list.map((m) => ({ ...m, id: nextId++, steps: m.steps?.map((s) => (s.status === 'pending' ? { ...s, status: 'skipped' as const } : s)) }));
    }
  } catch { /* ignore */ }
  return [];
}

export default function AssistantPanel() {
  const store = useStore();
  const { db } = store;
  const url = assistantUrlOf(db.settings.assistantUrl);
  const [open, setOpen] = useState(false);
  const [text, setText] = useState('');
  const [busy, setBusy] = useState(false);
  const [slow, setSlow] = useState(false);
  const [msgs, setMsgs] = useState<Msg[]>(loadHistory);
  const listRef = useRef<HTMLDivElement>(null);
  const inputRef = useRef<HTMLTextAreaElement>(null);

  useEffect(() => {
    try { sessionStorage.setItem(HISTORY_KEY, JSON.stringify(msgs.slice(-40))); } catch { /* ignore */ }
    listRef.current?.scrollTo({ top: listRef.current.scrollHeight, behavior: 'smooth' });
  }, [msgs]);
  useEffect(() => { if (open) inputRef.current?.focus(); }, [open]);

  const patchStep = (msgId: number, stepId: string, patch: Partial<StepState>) =>
    setMsgs((all) => all.map((m) => (m.id !== msgId ? m : { ...m, steps: m.steps?.map((s) => (s.id === stepId ? { ...s, ...patch } : s)) })));

  const send = async () => {
    const message = text.trim();
    if (!message || busy) return;
    setText('');
    setMsgs((m) => [...m, { id: nextId++, from: 'me', text: message }]);
    if (!url) {
      setMsgs((m) => [...m, { id: nextId++, from: 'bot', error: true, text: 'The assistant isn’t connected yet. Add its address in Settings → Assistant.' }]);
      return;
    }
    setBusy(true);
    const slowTimer = setTimeout(() => setSlow(true), 6000);
    try {
      const actions = await askAssistant(url, message);
      const steps = buildSteps(db, groundActions(message, expandExpenseList(message, actions))).map((s) => ({ ...s, status: 'pending' as const, values: Object.fromEntries(s.choices.map((c) => [c.key, c.value])) }));
      setMsgs((m) => [...m, { id: nextId++, from: 'bot', steps }]);
    } catch (e) {
      setMsgs((m) => [...m, { id: nextId++, from: 'bot', error: true, text: (e as Error).message }]);
    } finally {
      clearTimeout(slowTimer);
      setSlow(false);
      setBusy(false);
    }
  };

  const confirm = (msgId: number, s: StepState) => {
    try {
      const result = s.apply!(store, s.values);
      patchStep(msgId, s.id, { status: 'done', result, failure: undefined });
    } catch (e) {
      patchStep(msgId, s.id, { failure: (e as Error).message || 'Could not save this.' });
    }
  };

  return (
    <>
      {!open && (
        <button className="asst-fab" onClick={() => setOpen(true)} aria-label="Open assistant">
          <MessageSquare size={18} />
          <span>Assistant</span>
        </button>
      )}
      {open && (
        <aside className="asst-panel" role="dialog" aria-label="Assistant">
          <header className="asst-head">
            <div className="row">
              <span className="asst-mark"><Sparkles size={14} /></span>
              <div>
                <b>Assistant</b>
                <div className="tiny muted">{url ? 'Text it like you’d text the office' : 'Not connected'}</div>
              </div>
            </div>
            <button className="btn ghost icon" onClick={() => setOpen(false)} aria-label="Close assistant"><X size={16} /></button>
          </header>

          <div className="asst-list" ref={listRef}>
            {!msgs.length && (
              <div className="asst-bubble bot">
                {HELP}
                {!url && <div style={{ marginTop: 8 }}><Link to="/settings" onClick={() => setOpen(false)}><b>Connect the assistant in Settings →</b></Link></div>}
              </div>
            )}
            {msgs.map((m) => (
              <div key={m.id} className={`asst-msg ${m.from}`}>
                {m.text && <div className={`asst-bubble ${m.from} ${m.error ? 'err' : ''}`}>{m.text}</div>}
                {m.steps?.map((s) =>
                  s.answer ? (
                    <div key={s.id} className="asst-bubble bot">{s.answer}</div>
                  ) : (
                    <div key={s.id} className={`asst-card ${s.status}`}>
                      <div className="asst-card-title">{s.title}</div>
                      {s.lines.filter(Boolean).map((l, i) => <div key={i} className="small muted">{l}</div>)}
                      {s.status === 'pending' && s.choices.map((c) => (
                        <label key={c.key} className="asst-choice">
                          <span>{c.label}</span>
                          <select className="select" value={s.values[c.key] ?? ''} onChange={(e) => patchStep(m.id, s.id, { values: { ...s.values, [c.key]: e.target.value } })}>
                            {c.required && !s.values[c.key] && <option value="">Choose…</option>}
                            {c.options.map((o) => <option key={o.value} value={o.value}>{o.label}</option>)}
                          </select>
                        </label>
                      ))}
                      {s.error && s.status === 'pending' && <div className="small asst-warn">{s.error}</div>}
                      {s.failure && <div className="small asst-warn">{s.failure}</div>}
                      {s.status === 'pending' && (
                        <div className="row" style={{ marginTop: 10 }}>
                          <button className="btn primary sm" disabled={!!s.error || s.choices.some((c) => c.required && !s.values[c.key])} onClick={() => confirm(m.id, s)}>
                            <Check size={13} /> Confirm
                          </button>
                          <button className="btn ghost sm" onClick={() => patchStep(m.id, s.id, { status: 'skipped' })}>Skip</button>
                        </div>
                      )}
                      {s.status === 'done' && s.result && (
                        <div className="small asst-done"><Check size={13} /> {s.result.text} {s.result.link && <Link to={s.result.link} onClick={() => setOpen(false)}>View</Link>}</div>
                      )}
                      {s.status === 'skipped' && <div className="small muted">Not saved</div>}
                    </div>
                  ),
                )}
              </div>
            ))}
            {busy && <div className="asst-bubble bot muted">{slow ? 'Still working — the assistant can take a little longer right after the PC starts…' : 'Thinking…'}</div>}
          </div>

          <form className="asst-input" onSubmit={(e) => { e.preventDefault(); void send(); }}>
            <textarea
              ref={inputRef}
              rows={1}
              placeholder="e.g. Minh worked a full day today"
              value={text}
              maxLength={600}
              onChange={(e) => setText(e.target.value)}
              onKeyDown={(e) => { if (e.key === 'Enter' && !e.shiftKey) { e.preventDefault(); void send(); } }}
              aria-label="Message"
            />
            <button className="btn primary icon" type="submit" disabled={!text.trim() || busy} aria-label="Send"><Send size={15} /></button>
          </form>
        </aside>
      )}
    </>
  );
}
