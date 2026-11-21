# TOCHE Reno

Website for TOCHE Reno (tochereno.com), deployed as static assets on Cloudflare Workers.

- `index.html` – main site
- `shedbuilding.html` / `shedbuilding/index.html` – shed configurator (keep both copies identical)
- `media/` – web-optimized photos and videos used by the site
- `Tochereno/` – full-resolution originals (not deployed)
- `google-sheets-script.js` – Google Apps Script backend for reviews and bookings (paste into Apps Script; not deployed)
- `ops-app/` – source of the TOCHE Ops business-management app (not deployed)
- `manage/` – built copy of TOCHE Ops served at tochereno.com/manage (rebuild with `cd ops-app && npm run build:site`)
