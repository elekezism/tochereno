// PlayIndex Worker (Cloudflare Worker + D1). Static files in ../public are served
// by the assets binding. This code handles /api/*, the server-rendered pages
// (/game/:id, /genre/:slug, /genres) and sitemap.xml / robots.txt.
import { gamePage, genrePage, genresPage, gamesLikePage, notFoundPage, sitemap, robots, genreList, badgeSvg } from "./pages.js";

const TREND_DECAY = 0.85;
const MAX_BODY = 4096;
const REASONS = new Set(["broken", "wrong", "unsafe", "removal"]);
const HIDE_AFTER_FAILS = 2;   // consecutive failed link checks before a game is hidden
const CHECKS_PER_RUN = 40;    // stays under the free plan's 50 outbound requests per run

const json = (data, status = 200, extra = {}) =>
  new Response(JSON.stringify(data), {
    status,
    headers: { "content-type": "application/json; charset=utf-8", "x-content-type-options": "nosniff", ...extra },
  });

let gameList = null; // cached per isolate (games.json only changes on deploy)
async function loadGames(env, req) {
  if (!gameList) {
    const r = await env.ASSETS.fetch(new Request(new URL("/games.json", req ? req.url : "https://playindex.internal/")));
    gameList = (await r.json()).map((g) => ({ genres: [], modes: [], platforms: [], tags: [], added: "2000-01-01", ...g }));
  }
  return gameList;
}
async function knownGames(env, req) {
  return new Set((await loadGames(env, req)).map((g) => g.id));
}

const html = (body, status = 200) =>
  new Response(body, {
    status,
    headers: {
      "content-type": "text/html; charset=utf-8",
      "cache-control": status === 200 ? "public, max-age=60" : "no-store",
      "x-content-type-options": "nosniff",
      "referrer-policy": "strict-origin-when-cross-origin",
    },
  });

async function handlePage(req, env, path) {
  const origin = new URL(req.url).origin;
  const games = await loadGames(env, req);
  if (path === "/robots.txt") return new Response(robots(origin), { headers: { "content-type": "text/plain; charset=utf-8" } });
  if (path === "/sitemap.xml") return new Response(sitemap({ games, origin }), { headers: { "content-type": "application/xml; charset=utf-8" } });
  // Pages still render (with zero counts) if the database is unavailable.
  const stats = await getStats(env).catch((e) => { console.error(e); return {}; });
  // Games whose links keep failing are left out of every list and chart.
  const visible = games.filter((g) => !stats[g.id]?.down);
  let m;
  if ((m = path.match(/^\/game\/([^/]+)\/?$/))) {
    const game = games.find((g) => g.id === decodeURIComponent(m[1]));
    if (game) return html(gamePage({ game, games: visible, stats, origin }));
  } else if ((m = path.match(/^\/games-like\/([^/]+)\/?$/))) {
    const game = games.find((g) => g.id === decodeURIComponent(m[1]));
    if (game) return html(gamesLikePage({ game, games: visible, stats, origin }));
  } else if ((m = path.match(/^\/badge\/([^/]+)\.svg$/))) {
    const game = games.find((g) => g.id === decodeURIComponent(m[1]));
    if (game) {
      return new Response(badgeSvg({ game, games: visible, stats }), {
        headers: { "content-type": "image/svg+xml; charset=utf-8", "cache-control": "public, max-age=3600", "access-control-allow-origin": "*" },
      });
    }
  } else if ((m = path.match(/^\/genre\/([^/]+)\/?$/))) {
    const genre = genreList(visible).find((x) => x.slug === m[1]);
    if (genre) return html(genrePage({ genre, games: visible, stats, origin }));
  } else if (path === "/genres" || path === "/genres/") {
    return html(genresPage({ games: visible, stats, origin }));
  }
  return html(notFoundPage({ origin, games: visible }), 404);
}

async function voterHash(req, env) {
  const ip = req.headers.get("cf-connecting-ip") || "0.0.0.0";
  const ua = req.headers.get("user-agent") || "";
  const data = new TextEncoder().encode(`${env.VOTER_SALT || "playindex"}|${ip}|${ua}`);
  const buf = await crypto.subtle.digest("SHA-256", data);
  return [...new Uint8Array(buf)].slice(0, 16).map((b) => b.toString(16).padStart(2, "0")).join("");
}

async function readBody(req) {
  const len = Number(req.headers.get("content-length") || 0);
  if (len > MAX_BODY) throw new HttpError(413, "Request too large");
  const text = await req.text();
  if (text.length > MAX_BODY) throw new HttpError(413, "Request too large");
  try { return JSON.parse(text || "{}"); } catch { throw new HttpError(400, "Invalid JSON"); }
}

class HttpError extends Error {
  constructor(status, message) { super(message); this.status = status; }
}

const str = (v, max) => (typeof v === "string" ? v.trim().slice(0, max) : "");

async function getStats(env) {
  const [plays, recent, ratings, likes, down] = await env.DB.batch([
    env.DB.prepare("SELECT game_id, COUNT(*) AS n FROM clicks GROUP BY game_id"),
    env.DB.prepare("SELECT game_id, day, COUNT(*) AS n FROM clicks WHERE day >= date('now','-14 day') GROUP BY game_id, day"),
    env.DB.prepare("SELECT game_id, SUM(stars) AS s, COUNT(*) AS n FROM ratings GROUP BY game_id"),
    env.DB.prepare("SELECT game_id, COUNT(*) AS n FROM likes GROUP BY game_id"),
    env.DB.prepare("SELECT game_id, last_ok FROM link_health WHERE fails >= ?").bind(HIDE_AFTER_FAILS),
  ]);
  const out = {};
  const get = (id) => (out[id] ||= { plays: 0, trend: 0, trendPrev: 0, ratingSum: 0, ratingCount: 0, likes: 0 });
  for (const r of plays.results) get(r.game_id).plays = r.n;
  const today = Date.parse(new Date().toISOString().slice(0, 10));
  for (const r of recent.results) {
    const age = Math.max(0, Math.round((today - Date.parse(r.day)) / 864e5));
    get(r.game_id).trend += r.n * Math.pow(TREND_DECAY, age);
    // the same score as it stood at the end of yesterday (for ▲/▼ rank changes)
    if (age >= 1) get(r.game_id).trendPrev += r.n * Math.pow(TREND_DECAY, age - 1);
  }
  for (const r of ratings.results) Object.assign(get(r.game_id), { ratingSum: r.s, ratingCount: r.n });
  for (const r of likes.results) get(r.game_id).likes = r.n;
  for (const r of down.results) Object.assign(get(r.game_id), { down: true, lastOk: r.last_ok });
  return out;
}

async function handleApi(req, env, path) {
  if (path === "/api/stats" && req.method === "GET") {
    return json(await getStats(env), 200, { "cache-control": "no-store" });
  }
  if (req.method !== "POST") throw new HttpError(405, "Method not allowed");

  const body = await readBody(req);
  const voter = await voterHash(req, env);
  const games = await knownGames(env, req);

  if (path === "/api/click") {
    if (!games.has(body.id)) throw new HttpError(404, "Unknown game");
    await env.DB.prepare("INSERT OR IGNORE INTO clicks (game_id, day, voter) VALUES (?, date('now'), ?)")
      .bind(body.id, voter).run();
    return json({ ok: true });
  }

  if (path === "/api/rate") {
    const stars = Number(body.stars);
    if (!games.has(body.id)) throw new HttpError(404, "Unknown game");
    if (!Number.isInteger(stars) || stars < 1 || stars > 5) throw new HttpError(400, "Stars must be 1-5");
    await env.DB.prepare(
      `INSERT INTO ratings (game_id, voter, stars) VALUES (?, ?, ?)
       ON CONFLICT(game_id, voter) DO UPDATE SET stars = excluded.stars, updated = datetime('now')`
    ).bind(body.id, voter, stars).run();
    return json({ ok: true });
  }

  if (path === "/api/like") {
    if (!games.has(body.id)) throw new HttpError(404, "Unknown game");
    if (body.liked) {
      await env.DB.prepare("INSERT OR IGNORE INTO likes (game_id, voter) VALUES (?, ?)").bind(body.id, voter).run();
    } else {
      await env.DB.prepare("DELETE FROM likes WHERE game_id = ? AND voter = ?").bind(body.id, voter).run();
    }
    const { n } = await env.DB.prepare("SELECT COUNT(*) AS n FROM likes WHERE game_id = ?").bind(body.id).first();
    return json({ ok: true, likes: n });
  }

  if (path === "/api/report") {
    const id = body.id == null ? null : String(body.id);
    if (id !== null && !games.has(id)) throw new HttpError(404, "Unknown game");
    if (!REASONS.has(body.reason)) throw new HttpError(400, "Pick a reason");
    const { n } = await env.DB.prepare("SELECT COUNT(*) AS n FROM reports WHERE voter = ? AND created >= datetime('now','-1 day')").bind(voter).first();
    if (n >= 10) throw new HttpError(429, "Too many reports today. Try again tomorrow.");
    await env.DB.prepare("INSERT INTO reports (game_id, reason, details, voter) VALUES (?, ?, ?, ?)")
      .bind(id, body.reason, str(body.details, 500), voter).run();
    return json({ ok: true });
  }

  if (path === "/api/submit") {
    const title = str(body.title, 80);
    const url = str(body.url, 300);
    let parsed;
    try { parsed = new URL(url); } catch { throw new HttpError(400, "Enter a valid game URL"); }
    if (!title) throw new HttpError(400, "Enter a title");
    if (parsed.protocol !== "https:") throw new HttpError(400, "The game URL must start with https://");
    const { n } = await env.DB.prepare("SELECT COUNT(*) AS n FROM submissions WHERE voter = ? AND created >= datetime('now','-1 day')").bind(voter).first();
    if (n >= 5) throw new HttpError(429, "Too many submissions today. Try again tomorrow.");
    await env.DB.prepare("INSERT INTO submissions (title, url, description, genre, contact, voter) VALUES (?, ?, ?, ?, ?, ?)")
      .bind(title, parsed.href, str(body.description, 300), str(body.genre, 60), str(body.contact, 120), voter).run();
    return json({ ok: true });
  }

  throw new HttpError(404, "Not found");
}

// ---------- scheduled link check ----------
// A link counts as broken on a network error, a timeout, 404/410 or a 5xx.
// 401/403/429 usually mean bot protection, so they neither pass nor fail.
async function checkOne(url) {
  try {
    const res = await fetch(url, {
      redirect: "follow",
      signal: AbortSignal.timeout(10000),
      headers: { "user-agent": "PlayIndexLinkCheck/1.0", accept: "text/html,*/*" },
    });
    res.body?.cancel();
    if (res.status < 400) return { status: res.status, result: "ok" };
    if ([401, 403, 429].includes(res.status)) return { status: res.status, result: "unknown" };
    return { status: res.status, result: "fail" };
  } catch {
    return { status: 0, result: "fail" };
  }
}

export async function checkLinks(env, limit = CHECKS_PER_RUN) {
  const games = await loadGames(env);
  const { results } = await env.DB.prepare("SELECT game_id, checked FROM link_health").all();
  const lastChecked = new Map(results.map((r) => [r.game_id, r.checked || ""]));
  // Oldest-checked first, never-checked before everything else.
  const due = [...games].sort((a, b) => (lastChecked.get(a.id) ?? "").localeCompare(lastChecked.get(b.id) ?? "")).slice(0, limit);
  const checks = await Promise.all(due.map(async (g) => ({ g, ...(await checkOne(g.url)) })));
  await env.DB.batch(checks.map(({ g, status, result }) =>
    env.DB.prepare(
      `INSERT INTO link_health (game_id, status, fails, checked, last_ok)
       VALUES (?1, ?2, ?3, datetime('now'), CASE WHEN ?4 THEN datetime('now') END)
       ON CONFLICT(game_id) DO UPDATE SET
         status = ?2,
         fails = CASE ?5 WHEN 'ok' THEN 0 WHEN 'fail' THEN link_health.fails + 1 ELSE link_health.fails END,
         checked = datetime('now'),
         last_ok = CASE WHEN ?4 THEN datetime('now') ELSE link_health.last_ok END`
    ).bind(g.id, status, result === "fail" ? 1 : 0, result === "ok" ? 1 : 0, result)
  ));
  const summary = checks.map(({ g, status, result }) => `${g.id}:${result}(${status})`).join(" ");
  console.log(`link check: ${checks.length} games: ${summary}`);
  return checks.map(({ g, status, result }) => ({ id: g.id, status, result }));
}

export default {
  async scheduled(event, env, ctx) {
    ctx.waitUntil(checkLinks(env));
  },

  async fetch(req, env) {
    const path = new URL(req.url).pathname;
    if (!path.startsWith("/api/")) {
      if (/^\/(game|genre|games-like|badge)\/|^\/genres\/?$|^\/(sitemap\.xml|robots\.txt)$/.test(path)) {
        try { return await handlePage(req, env, path); }
        catch (err) { console.error(err); return new Response("Something went wrong", { status: 500 }); }
      }
      return env.ASSETS.fetch(req);
    }
    try {
      return await handleApi(req, env, path);
    } catch (err) {
      if (err instanceof HttpError) return json({ error: err.message }, err.status);
      console.error(err);
      return json({ error: "Something went wrong" }, 500);
    }
  },
};
