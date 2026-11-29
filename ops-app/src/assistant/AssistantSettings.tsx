import { useState } from 'react';
import { useStore } from '../data/store';
import { Card, TextField, useToast } from '../components/ui';
import { assistantUrlOf, DEFAULT_ASSISTANT_URL, pingAssistant } from './client';

/** Settings card: where the assistant API lives (default: the office PC via Cloudflare Tunnel). */
export default function AssistantSettings() {
  const { db, updateSettings } = useStore();
  const toast = useToast();
  const [url, setUrl] = useState(assistantUrlOf(db.settings.assistantUrl));
  const [status, setStatus] = useState<{ tone: 'good' | 'bad' | 'muted'; text: string } | null>(null);
  const valid = !url.trim() || /^https?:\/\/[^\s]+$/i.test(url.trim());

  const save = (e: React.FormEvent) => {
    e.preventDefault();
    if (!valid) return;
    const clean = url.trim().replace(/\/+$/, '');
    updateSettings({ assistantUrl: clean && clean !== DEFAULT_ASSISTANT_URL ? clean : undefined });
    if (!clean) setUrl(DEFAULT_ASSISTANT_URL);
    toast(clean && clean !== DEFAULT_ASSISTANT_URL ? 'Assistant address saved' : 'Using the default assistant address');
  };

  const test = async () => {
    setStatus({ tone: 'muted', text: 'Checking…' });
    try {
      const r = await pingAssistant(url.trim());
      setStatus(r.ok ? { tone: 'good', text: `Connected · model ${r.model || 'loaded'}` } : { tone: 'bad', text: 'Server is up but the model has not loaded. Check assistant/server/server.err.log on the PC.' });
    } catch {
      setStatus({ tone: 'bad', text: 'Could not reach that address. Is the assistant PC on?' });
    }
  };

  return (
    <Card title="Assistant" subtitle="Chat box that turns messages into expenses, hours, projects and more">
      <form className="stack" onSubmit={save}>
        <TextField label="Assistant address" placeholder={DEFAULT_ASSISTANT_URL} value={url} onChange={(e) => setUrl(e.target.value)} />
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
