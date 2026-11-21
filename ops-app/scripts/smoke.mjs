// Smoke test: builds must exist (npm run build). Serves dist/, opens every route in
// Chromium in light and dark mode at desktop and phone width, and fails on any page
// error, console error, or horizontal overflow. Usage: node scripts/smoke.mjs [--shots dir]
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, join } from 'node:path';
import { createRequire } from 'node:module';
const { chromium } = createRequire(import.meta.url)('playwright');

const DIST = new URL('../dist/', import.meta.url).pathname;
const shotsIdx = process.argv.indexOf('--shots');
const SHOTS = shotsIdx > -1 ? process.argv[shotsIdx + 1] : null;
const types = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml' };
const server = createServer(async (req, res) => {
  const path = decodeURIComponent((req.url || '/').split('?')[0]);
  try {
    const body = await readFile(join(DIST, path === '/' ? 'index.html' : path));
    res.writeHead(200, { 'content-type': types[extname(path)] || 'text/html' });
    res.end(body);
  } catch { res.writeHead(404); res.end('not found'); }
}).listen(0);
const base = `http://localhost:${server.address().port}/`;

const routes = ['/', '/planner', '/projects', '/projects/pr_mill', '/tasks', '/estimates', '/estimates/es_1', '/invoices', '/invoices/in_8', '/costs', '/clients', '/clients/cl_chen', '/team', '/reports', '/settings', '/search?q=mill'];
const browser = await chromium.launch();
let failures = 0;
for (const [vw, vh, tag] of [[1440, 900, 'desktop'], [390, 844, 'phone']]) {
  for (const theme of ['light', 'dark']) {
    const ctx = await browser.newContext({ viewport: { width: vw, height: vh } });
    await ctx.addInitScript((t) => { try { localStorage.setItem('toche-ops.theme', t); } catch {} }, theme);
    // Block external font requests (offline-safe).
    await ctx.route(/fonts\.(googleapis|gstatic)\.com/, (r) => r.abort());
    const page = await ctx.newPage();
    const errors = [];
    page.on('pageerror', (e) => errors.push(`pageerror: ${e.message}`));
    page.on('console', (m) => { if (m.type() === 'error' && !/fonts\.g|ERR_FAILED/.test(m.text())) errors.push(`console: ${m.text()}`); });
    for (const r of routes) {
      errors.length = 0;
      await page.goto(`${base}#${r}`);
      await page.waitForTimeout(350);
      const overflow = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
      const text = await page.locator('main').innerText().catch(() => '');
      const problems = [...errors];
      if (overflow > 1) problems.push(`horizontal overflow ${overflow}px`);
      if (/Coming soon|Page not found/.test(text)) problems.push('placeholder or not-found page');
      if (!text.trim()) problems.push('empty main');
      if (problems.length) { failures++; console.log(`FAIL [${tag}/${theme}] ${r}\n   - ${problems.join('\n   - ')}`); }
      if (SHOTS && theme === 'light' || SHOTS && tag === 'desktop') {
        await page.screenshot({ path: `${SHOTS}/${tag}-${theme}${r.replace(/[\/?=]/g, '_') || '_home'}.png`, fullPage: true });
      }
    }
    await ctx.close();
  }
}
await browser.close();
server.close();
console.log(failures ? `\n${failures} failure(s)` : '\nALL ROUTES OK');
process.exit(failures ? 1 : 0);
