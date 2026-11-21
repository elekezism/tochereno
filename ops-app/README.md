# TOCHE Ops

Web app for running TOCHE Reno day to day: crew planner, projects, tasks,
estimates, invoices, costs and timesheets, clients, team, and reports.

```bash
cd ops-app
npm install
npm run dev        # http://localhost:5173
npm run build      # static build in dist/ (works from any folder or static host)
npm test           # data/store unit tests
node scripts/smoke.mjs   # after a build: opens every page desktop/phone, light/dark
```

**Data lives in the browser** (localStorage) of whoever uses it; it is not shared
between devices or people yet. Use Settings → Export backup / Import backup to move
or keep data. Settings → Reset to sample data restores the demo content.

Published at tochereno.com/manage: run `npm run build:site`, which writes the build to
`../manage/`, then commit `manage/`. The `ops-app/` source itself is not deployed.

Layout: `src/data` (types, store, sample data), `src/components` (shell, UI kit,
charts), `src/pages` (one file per route; `pages/ops` and `pages/biz` hold page
helpers), `src/styles`.
