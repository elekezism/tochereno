#!/usr/bin/env node
// Builds PlayIndex as plain files for a static host such as GitHub Pages.
//
//   node tools/build-static.mjs [--base /tochereno] [--origin https://elekezism.github.io] [--out dist]
//
// Pre-renders every game, games-like and genre page with the same templates
// the Worker uses, in "static mode": there's no backend, so shared play counts,
// ratings and chart positions are left out, and likes, ratings and plays are
// kept in each visitor's browser. The site can live in a sub-folder (--base),
// as it does on a project's GitHub Pages address.

import fs from "node:fs/promises";
import path from "node:path";
import { fileURLToPath } from "node:url";
import {
  setStaticMode, gamePage, gamesLikePage, genrePage, genresPage, notFoundPage, sitemap, robots, genreList,
} from "../src/pages.js";

const here = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(here, "..");
const PUBLIC = path.join(ROOT, "public");

const args = process.argv.slice(2);
const opt = (name, fallback) => { const i = args.indexOf(`--${name}`); return i >= 0 ? args[i + 1] : fallback; };
const BASE = (opt("base", process.env.SITE_BASE ?? "/tochereno") || "").replace(/\/+$/, "");
const HOST = (opt("origin", process.env.SITE_ORIGIN ?? "https://elekezism.github.io")).replace(/\/+$/, "");
const ORIGIN = HOST + BASE;
const OUT = path.resolve(ROOT, opt("out", "dist"));

// Root-relative links ("/game/x", "/styles.css") get the base folder in front.
// Links that already have it, protocol-relative ones ("//") and anchors are left alone.
const withBase = (html) => BASE
  ? html.replace(/\b(href|src|action)="\/(?!\/)/g, (m, attr, off, str) =>
      str.startsWith(BASE.slice(1) + "/", off + m.length) || str.startsWith(BASE.slice(1) + '"', off + m.length) ? m : `${attr}="${BASE}/`)
  : html;

async function write(rel, content) {
  const file = path.join(OUT, rel);
  await fs.mkdir(path.dirname(file), { recursive: true });
  await fs.writeFile(file, content);
}

async function main() {
  await fs.rm(OUT, { recursive: true, force: true });
  await fs.cp(PUBLIC, OUT, { recursive: true });

  // Media paths in games.json are root-relative; give them the base folder.
  const games = JSON.parse(await fs.readFile(path.join(PUBLIC, "games.json"), "utf8"));
  const media = (p) => (typeof p === "string" && p.startsWith("/") && !p.startsWith("//") ? BASE + p : p);
  for (const g of games) {
    g.genres ||= []; g.modes ||= []; g.platforms ||= []; g.tags ||= []; g.added ||= "2000-01-01";
    if (g.image) g.image = media(g.image);
    if (g.preview) g.preview = media(g.preview);
    if (g.screenshots) g.screenshots = g.screenshots.map(media);
  }
  await write("games.json", JSON.stringify(games));

  // Home page: mark it static so app.js links to the pre-rendered pages.
  let index = await fs.readFile(path.join(PUBLIC, "index.html"), "utf8");
  index = index.replace(/<head>/i, '<head>\n  <meta name="pi-static" content="1">');
  await write("index.html", withBase(index));

  setStaticMode(true);
  const stats = {};
  const page = (rel, html) => write(rel, withBase(html));
  for (const game of games) {
    const id = encodeURIComponent(game.id);
    await page(`game/${id}/index.html`, gamePage({ game, games, stats, origin: ORIGIN }));
    await page(`games-like/${id}/index.html`, gamesLikePage({ game, games, stats, origin: ORIGIN }));
  }
  const genres = genreList(games);
  for (const genre of genres) await page(`genre/${genre.slug}/index.html`, genrePage({ genre, games, stats, origin: ORIGIN }));
  await page("genres/index.html", genresPage({ games, stats, origin: ORIGIN }));
  await page("404.html", notFoundPage({ origin: ORIGIN, games }));
  await write("sitemap.xml", sitemap({ games, origin: ORIGIN }));
  // A project site's robots.txt isn't read by crawlers (only the domain root's is), but it does no harm.
  await write("robots.txt", robots(ORIGIN));
  await write(".nojekyll", ""); // serve files as they are, no Jekyll processing

  console.log(`Built ${games.length} games, ${genres.length} genres into ${path.relative(process.cwd(), OUT) || "."} for ${ORIGIN}/`);
}

main().catch((e) => { console.error(e); process.exit(1); });
