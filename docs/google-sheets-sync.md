# Google Sheets sync – setup and how it works

TOCHE Ops keeps its data in a Google Sheet called **TOCHE Ops data** in your Google Drive, so the
office PC, your phone and any browser show the same projects, crew, payments and invoices.

## One-time setup in Google Cloud (about 15 minutes)

Google needs to know the app is allowed to ask for sign-in. This is free.

1. Go to **console.cloud.google.com** and sign in with the Google account that should own the data.
2. Top bar → project picker → **New project** → name `TOCHE Ops` → **Create**, then select it.
3. **APIs & Services → Library**: search **Google Sheets API** → **Enable**. Back to Library,
   search **Google Drive API** → **Enable**.
4. **Google Auth Platform** (or *APIs & Services → OAuth consent screen*) → **Get started**:
   - App name `TOCHE Ops`, user support email = your email → Next
   - Audience: **External** → Next
   - Contact email = your email → Next → agree → **Create**
5. **Data Access** → **Add or remove scopes** → tick
   `.../auth/drive.file` ("See, edit, create and delete only the specific Google Drive files you use
   with this app") → **Update** → **Save**.
   This is the only permission the app asks for: it can open the sheet it created, nothing else in
   your Drive.
6. **Audience** → **Publish app** → Confirm. (Because drive.file is a basic permission, Google does
   not need to review the app. Until then, only "test users" you add on this page can sign in.)
7. **Clients** → **Create client** → Application type **Web application**, name `tochereno.com`.
   Under **Authorized JavaScript origins** add:
   - `https://tochereno.com`
   - `https://www.tochereno.com`
   - `http://localhost:5173` (for testing on the PC)

   No redirect URIs are needed → **Create**.
8. Copy the **Client ID** (ends in `.apps.googleusercontent.com`). It is not a secret: it is
   built into the app (`BUILT_IN_CLIENT_ID` in `ops-app/src/sync/SyncProvider.tsx`), or paste it in
   **Settings → Google Sheets sync → Client ID**.

## Connecting devices

1. **First, the browser that has your real data**: Settings → Google Sheets sync →
   **Connect Google Sheets** → pick your Google account → Allow. The sheet is created and your data
   copied into it.
2. **Every other device or browser**: same button, same Google account. It switches to the shared
   data. A backup file of what that browser had is downloaded first, just in case.
   If both sides have different real data, you're asked: use the sheet's data, combine both, or
   replace the sheet.

After that it's automatic: changes upload about 2 seconds after you make them, and each device
checks for other devices' changes every 30 seconds and whenever you switch back to the app.

## Good to know

- **Sign-in lasts about an hour.** Google doesn't let a website stay signed in silently, so after
  an hour (or after reopening the page) a yellow bar says *sync is paused* – click **Sign in to
  Google**. Your edits are kept in the browser meanwhile and upload once you sign in.
- **Offline** works: changes wait in the browser and upload when you're back online.
- **Two devices changing the same record at once**: the device that syncs second keeps its
  version, and says so. Changes to different records are always combined. Deleting something
  wins over an edit made at the same time elsewhere.
- **Editing the sheet by hand** is fine: change values, add rows (give each a unique `id`), delete
  rows. Don't rename tabs or header cells, and keep the `id` column. Lists such as an invoice's
  line items are stored as JSON in columns ending in "(json)".
- **Uploaded documents** larger than ~45 KB stay only in the browser they were uploaded on (Google
  Sheets cells can't hold them); their names still sync.
- **Disconnect** (Settings) stops syncing that browser; nothing is deleted.

## How it works (for developers)

`ops-app/src/sync/`:

| File | Role |
|---|---|
| `google.ts` | Google Identity Services token sign-in (scope `drive.file`), Drive/Sheets REST calls. Each save is one atomic `spreadsheets.batchUpdate`. |
| `sheetFormat.ts` | DB ⇄ tabs: one tab per collection, header row = field names, `settings` and `_meta` tabs. |
| `merge.ts` | Three-way, per-record merge (base = last synced version). |
| `engine.ts` | Sync loop: compare the sheet's save stamp (`rev:writeId` in `_meta`), push or pull + merge, re-check the stamp after each push to catch two devices saving in the same moment. |
| `SyncProvider.tsx` | React wiring: debounce, 30 s polling, first-connect choice dialog, backups. |
| `SyncSettings.tsx` | The Settings card. |

Tests: `src/sync/sync.test.ts` (round trip, hand edits, merge rules, two simulated devices).
