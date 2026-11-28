import { useState } from 'react';
import { useStore } from '../data/store';
import { Card, TextField, useToast } from '../components/ui';
import { pingAssistant } from './client';

/** Settings card: where the assistant API lives (a free Hugging Face Space). */
export default function AssistantSettings() {
  const { db, updateSettings } = useStore();
  const toast = useToast();
  const [url, setUrl] = useState(db.settings.assistantUrl ?? '');
  const [status, setStatus] = useState<{ tone: 'good' | 'bad' | 'muted'; text: string } | null>(null);
  const valid = !url.trim() || /^https?:\/\/[^\s]+$/i.test(url.trim());

  const save = (e: React.FormEvent) => {
    e.preventDefault();
    if (!valid) return;
    updateSettings({ assistantUrl: url.trim().replace(/\/+$/, '') || undefined });
    toast(url.trim() ? 'Assistant address saved' : 'Assistant disconnected');
  };

  const test = async () => {
    setStatus({ tone: 'muted', text: 'Checking… (a sleeping free server can take a minute to wake)' });
    try {
      const r = await pingAssistant(url.trim());
      setStatus(r.ok ? { tone: 'good', text: `Connected · model ${r.model || 'loaded'}` } : { tone: 'bad', text: 'Server is up but the model has not loaded. Check the Space logs.' });
    } catch {
      setStatus({ tone: 'bad', text: 'Could not reach that address.' });
    }
  };

  return (
    <Card title="Assistant" subtitle="Chat box that turns messages into expenses, hours, projects and more">
      <form className="stack" onSubmit={save}>
        <TextField label="Assistant address" placeholder="https://your-name-toche-assistant.hf.space" value={url} onChange={(e) => setUrl(e.target.value)} />
        {!valid && <div className="small" style={{ color: 'var(--bad)' }}>Enter a full address starting with https://</div>}
        <p className="small muted">Only the message text is sent to this server. Your business data stays in this browser; the app matches names and asks you to confirm before saving.</p>
        <div className="row wrap">
          <button type="submit" className="btn primary" disabled={!valid}>Save</button>
          <button type="button" className="btn" disabled={!url.trim() || !valid} onClick={() => void test()}>Test connection</button>
        </div>
        {status && <div className="small" style={{ color: status.tone === 'muted' ? 'var(--muted)' : `var(--${status.tone})` }}>{status.text}</div>}
      </form>
    </Card>
  );
}
