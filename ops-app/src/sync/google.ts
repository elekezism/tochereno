// Google sign-in (Google Identity Services, token model) and the Sheets/Drive calls.
// Scope drive.file: the app only sees spreadsheets it created itself, not the rest of your Drive.

import { ALL_TABS, stampOf, type Cell, type Grid, type Tabs } from './sheetFormat';

export const SCOPE = 'https://www.googleapis.com/auth/drive.file';
const SHEETS = 'https://sheets.googleapis.com/v4/spreadsheets';
const DRIVE = 'https://www.googleapis.com/drive/v3/files';
const APP_KEY = 'tocheOps';
const APP_VALUE = 'v1';

export class AuthNeeded extends Error {}
export class Offline extends Error {}

export interface SheetRef { id: string; url: string; name: string }

/** The slice of Google's API the sync engine uses; faked in tests. */
export interface SheetApi {
  find(): Promise<SheetRef | null>;
  create(title: string): Promise<SheetRef>;
  /** "rev:writeId" of the sheet's last save – cheap to read. */
  readStamp(id: string): Promise<string>;
  readTabs(id: string): Promise<Tabs>;
  writeTabs(id: string, tabs: Tabs): Promise<void>;
}

// ------------------------------------------------------------------ sign-in

type TokenResponse = { access_token?: string; expires_in?: number; error?: string };
type TokenClient = { requestAccessToken(o?: { prompt?: string }): void; callback: (r: TokenResponse) => void };
declare global {
  interface Window {
    google?: { accounts: { oauth2: {
      initTokenClient(c: { client_id: string; scope: string; callback: (r: TokenResponse) => void; error_callback?: (e: { type: string }) => void }): TokenClient;
      revoke(token: string, done?: () => void): void;
    } } };
  }
}

let gisLoading: Promise<void> | null = null;
/** Loads Google's sign-in script ahead of time, so the sign-in popup opens straight from the click. */
export function loadGis(): Promise<void> {
  if (window.google?.accounts?.oauth2) return Promise.resolve();
  gisLoading ??= new Promise((resolve, reject) => {
    const s = document.createElement('script');
    s.src = 'https://accounts.google.com/gsi/client';
    s.async = true;
    s.onload = () => resolve();
    s.onerror = () => { gisLoading = null; reject(new Offline('Could not load Google sign-in.')); };
    document.head.appendChild(s);
  });
  return gisLoading;
}

let token: { value: string; expires: number } | null = null;
export const hasToken = () => !!token && token.expires > Date.now() + 60_000;
export const forgetToken = () => { token = null; };

/** Opens Google's sign-in popup. Must run from a click (browsers block popups otherwise). */
export async function signIn(clientId: string, consent = false): Promise<void> {
  await loadGis();
  await new Promise<void>((resolve, reject) => {
    const client = window.google!.accounts.oauth2.initTokenClient({
      client_id: clientId,
      scope: SCOPE,
      callback: (r) => {
        if (r.error || !r.access_token) return reject(new AuthNeeded(r.error || 'Google sign-in was cancelled.'));
        token = { value: r.access_token, expires: Date.now() + (r.expires_in ?? 3600) * 1000 };
        resolve();
      },
      error_callback: (e) => reject(new AuthNeeded(e.type === 'popup_closed' ? 'Google sign-in was closed.' : `Google sign-in failed (${e.type}).`)),
    });
    client.requestAccessToken({ prompt: consent ? 'consent' : '' });
  });
}

export async function signOut(): Promise<void> {
  const t = token?.value;
  token = null;
  if (t && window.google?.accounts?.oauth2) window.google.accounts.oauth2.revoke(t);
}

async function call<T>(url: string, init: RequestInit = {}): Promise<T> {
  if (!hasToken()) throw new AuthNeeded('Sign in to Google again to keep syncing.');
  let res: Response;
  try {
    res = await fetch(url, { ...init, headers: { ...(init.headers ?? {}), Authorization: `Bearer ${token!.value}`, 'Content-Type': 'application/json' } });
  } catch {
    throw new Offline('No connection to Google.');
  }
  if (res.status === 401) { token = null; throw new AuthNeeded('Sign in to Google again to keep syncing.'); }
  if (!res.ok) {
    let msg = `Google answered ${res.status}`;
    try { msg = ((await res.json()) as { error?: { message?: string } }).error?.message || msg; } catch { /* keep default */ }
    throw new Error(msg);
  }
  return (await res.json()) as T;
}

// ------------------------------------------------------------------ sheets

const refOf = (f: { id: string; name: string; webViewLink?: string }): SheetRef => ({
  id: f.id, name: f.name, url: f.webViewLink ?? `https://docs.google.com/spreadsheets/d/${f.id}/edit`,
});

const cellData = (v: Cell) =>
  typeof v === 'number' ? { userEnteredValue: { numberValue: v } }
    : typeof v === 'boolean' ? { userEnteredValue: { boolValue: v } }
      : v === '' ? {} : { userEnteredValue: { stringValue: v } };

export const googleApi: SheetApi = {
  async find() {
    const q = encodeURIComponent(`appProperties has { key='${APP_KEY}' and value='${APP_VALUE}' } and trashed=false`);
    const r = await call<{ files: { id: string; name: string; webViewLink?: string }[] }>(
      `${DRIVE}?q=${q}&orderBy=createdTime&fields=files(id,name,webViewLink)&spaces=drive`);
    return r.files[0] ? refOf(r.files[0]) : null;
  },

  async create(title) {
    const sheet = await call<{ spreadsheetId: string; spreadsheetUrl: string }>(SHEETS, {
      method: 'POST',
      body: JSON.stringify({
        properties: { title },
        sheets: ALL_TABS.map((t, i) => ({ properties: { sheetId: i + 1, title: t, gridProperties: { frozenRowCount: 1 } } })),
      }),
    });
    // Tag it so every device (and only this app) can find it again.
    await call(`${DRIVE}/${sheet.spreadsheetId}`, { method: 'PATCH', body: JSON.stringify({ appProperties: { [APP_KEY]: APP_VALUE } }) });
    return { id: sheet.spreadsheetId, url: sheet.spreadsheetUrl, name: title };
  },

  async readStamp(id) {
    const r = await call<{ values?: Grid }>(`${SHEETS}/${id}/values/${encodeURIComponent('_meta!A1:B10')}?valueRenderOption=UNFORMATTED_VALUE`);
    return stampOf(r.values);
  },

  async readTabs(id) {
    const meta = await call<{ sheets: { properties: { title: string } }[] }>(`${SHEETS}/${id}?fields=sheets.properties.title`);
    const titles = meta.sheets.map((s) => s.properties.title).filter((t) => ALL_TABS.includes(t));
    if (!titles.length) return {};
    const qs = titles.map((t) => `ranges=${encodeURIComponent(t)}`).join('&');
    const r = await call<{ valueRanges: { range: string; values?: Grid }[] }>(
      `${SHEETS}/${id}/values:batchGet?${qs}&valueRenderOption=UNFORMATTED_VALUE&dateTimeRenderOption=SERIAL_NUMBER`);
    const tabs: Tabs = {};
    r.valueRanges.forEach((vr, i) => { tabs[titles[i]!] = vr.values ?? []; });
    return tabs;
  },

  /** Rewrites every tab in one atomic request, so another device never reads half a save. */
  async writeTabs(id, tabs) {
    const meta = await call<{ sheets: { properties: { sheetId: number; title: string } }[] }>(`${SHEETS}/${id}?fields=sheets.properties(sheetId,title)`);
    const ids = new Map(meta.sheets.map((s) => [s.properties.title, s.properties.sheetId]));
    let next = Math.max(100, ...ids.values()) + 1;
    const requests: unknown[] = [];
    for (const [title, grid] of Object.entries(tabs)) {
      let sheetId = ids.get(title);
      if (sheetId === undefined) {
        sheetId = next++;
        requests.push({ addSheet: { properties: { sheetId, title, gridProperties: { frozenRowCount: 1 } } } });
      }
      const cols = Math.max(2, ...grid.map((r) => r.length));
      requests.push(
        { updateSheetProperties: { properties: { sheetId, gridProperties: { rowCount: grid.length + 20, columnCount: cols + 1, frozenRowCount: 1 } }, fields: 'gridProperties(rowCount,columnCount,frozenRowCount)' } },
        { updateCells: { range: { sheetId }, fields: 'userEnteredValue' } },
        { updateCells: { start: { sheetId, rowIndex: 0, columnIndex: 0 }, rows: grid.map((r) => ({ values: r.map(cellData) })), fields: 'userEnteredValue' } },
        { repeatCell: { range: { sheetId, startRowIndex: 0, endRowIndex: 1 }, cell: { userEnteredFormat: { textFormat: { bold: true } } }, fields: 'userEnteredFormat.textFormat.bold' } },
      );
    }
    await call(`${SHEETS}/${id}:batchUpdate`, { method: 'POST', body: JSON.stringify({ requests }) });
  },
};
