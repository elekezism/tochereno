import { useState } from 'react';
import { Cloud, CloudOff, ExternalLink, RefreshCw } from 'lucide-react';
import { Card, ConfirmDialog, TextField } from '../components/ui';
import { useSync } from './SyncProvider';

const ago = (d?: Date) => {
  if (!d) return '';
  const s = Math.round((Date.now() - d.getTime()) / 1000);
  return s < 10 ? 'just now' : s < 60 ? `${s}s ago` : s < 3600 ? `${Math.round(s / 60)} min ago` : d.toLocaleTimeString();
};

/** Settings card: keep the data in a Google Sheet so every device shows the same thing. */
export default function SyncSettings() {
  const sync = useSync();
  const [busy, setBusy] = useState(false);
  const [editId, setEditId] = useState(!sync.clientId);
  const [idDraft, setIdDraft] = useState(sync.clientId);
  const [confirmOff, setConfirmOff] = useState(false);
  const connected = !!sync.sheet;
  const act = async (f: () => Promise<void>) => { setBusy(true); try { await f(); } finally { setBusy(false); } };

  const line: Record<string, string> = {
    off: 'Not connected – data is only in this browser.',
    syncing: 'Syncing…',
    synced: `Synced ${ago(sync.lastSynced)}`,
    signin: 'Paused – sign in to Google again to keep syncing.',
    offline: 'Offline – changes are kept here and sync when you’re back online.',
    error: 'Sync problem',
  };
  const tone = sync.status === 'synced' ? 'var(--good)' : sync.status === 'error' || sync.status === 'signin' ? 'var(--bad)' : 'var(--muted)';

  return (
    <Card title="Google Sheets sync" subtitle="Same data on every phone, PC and browser"
      action={connected ? <Cloud size={16} /> : <CloudOff size={16} />}>
      <div className="stack" style={{ gap: 10 }}>
        <div className="small" style={{ color: tone }} role="status">
          <b>{connected || sync.status !== 'off' ? line[sync.status] : line.off}</b>
          {sync.detail && <div>{sync.detail}</div>}
        </div>

        {connected ? (
          <>
            <p className="small muted">
              Saved in the Google Sheet <b>{sync.sheet!.name}</b> in your Google Drive. Sign in with the same Google account on each device.
              You can view or correct data in the sheet; keep the <i>id</i> column and the header rows as they are.
            </p>
            <div className="row wrap">
              {sync.status === 'signin' || sync.status === 'error' ? (
                <button className="btn primary" disabled={busy} onClick={() => act(sync.reconnect)}><RefreshCw size={14} /> Sign in to Google</button>
              ) : (
                <button className="btn" disabled={busy || sync.status === 'syncing'} onClick={() => act(sync.syncNow)}><RefreshCw size={14} /> Sync now</button>
              )}
              <a className="btn" href={sync.sheet!.url} target="_blank" rel="noreferrer"><ExternalLink size={14} /> Open sheet</a>
              <button className="btn ghost" onClick={() => setConfirmOff(true)}>Disconnect</button>
            </div>
          </>
        ) : (
          <>
            <p className="small muted">
              Connect your Google account. The app creates a sheet called “TOCHE Ops data” in your Drive (it can’t see your other files).
              On your first device your current data is copied into it; on other devices you’ll switch to the shared data
              (a backup file of what was there is downloaded first).
            </p>
            {editId ? (
              <form className="stack" style={{ gap: 8 }} onSubmit={(e) => { e.preventDefault(); sync.setClientId(idDraft); setEditId(false); }}>
                <TextField label="Google OAuth client ID" placeholder="1234…apps.googleusercontent.com" value={idDraft} onChange={(e) => setIdDraft(e.target.value)} />
                <div className="row"><button className="btn" type="submit" disabled={!/\.apps\.googleusercontent\.com$/.test(idDraft.trim())}>Save client ID</button></div>
              </form>
            ) : (
              <div className="row wrap">
                <button className="btn primary" disabled={busy || !sync.clientId} onClick={() => act(sync.connect)}><Cloud size={14} /> Connect Google Sheets</button>
                <button className="btn ghost small" onClick={() => setEditId(true)}>Client ID</button>
              </div>
            )}
          </>
        )}
      </div>
      {confirmOff && (
        <ConfirmDialog
          title="Stop syncing this browser?"
          confirmLabel="Disconnect"
          message="This browser keeps its current data but stops syncing. The Google Sheet and other devices are not changed."
          onCancel={() => setConfirmOff(false)}
          onConfirm={() => { setConfirmOff(false); void sync.disconnect(); }}
        />
      )}
    </Card>
  );
}
