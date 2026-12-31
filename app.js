// PlayIndex front end. Works in two modes:
//  - "live": the Cloudflare Worker at /api/* stores plays and ratings for everyone.
//  - "local": no API reachable (e.g. opened as plain static files); plays and
//    ratings are kept in this browser only so the page still works.

const $ = (s, el = document) => el.querySelector(s);
const API = "api";
// Set on the pre-rendered GitHub Pages build: game pages exist, but there's no API.
const STATIC = !!document.querySelector('meta[name="pi-static"]');
const PRIOR_MEAN = 3.5;   // Bayesian rating prior
const PRIOR_WEIGHT = 5;   // how many "virtual votes" the prior is worth
const TREND_DECAY = 0.85; // per-day decay for trending score

const state = {
  games: [],
  stats: {},
  live: false,
  view: "trending",
  q: "",
  genres: new Set(),
  mode: "",
  platform: "",
  limit: 24,
};
const PAGE = 24;

// ---------- browser storage (always wrapped: may be blocked) ----------
const store = {
  get(key, fallback) {
    try { const v = localStorage.getItem(key); return v ? JSON.parse(v) : fallback; } catch { return fallback; }
  },
  set(key, value) {
    try { localStorage.setItem(key, JSON.stringify(value)); } catch { /* ignore */ }
  },
};
const myRatings = () => store.get("pi.myRatings", {});
const history = () => store.get("pi.history", []);
const myLikes = () => store.get("pi.liked", {});

// ---------- helpers ----------
const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const safeUrl = (u) => { try { const x = new URL(u); return x.protocol === "https:" || x.protocol === "http:" ? x.href : "#"; } catch { return "#"; } };
const fmt = (n) => n >= 1e6 ? (n / 1e6).toFixed(1) + "M" : n >= 1e3 ? (n / 1e3).toFixed(1) + "k" : String(n);
const hash = (s) => { let h = 2166136261; for (const c of s) h = Math.imul(h ^ c.charCodeAt(0), 16777619); return h >>> 0; };
const initials = (t) => t.replace(/[^\p{L}\p{N} ]/gu, "").split(/\s+/).filter(Boolean).slice(0, 2).map((w) => w[0]).join("").toUpperCase();
const daysAgo = (iso) => Math.floor((Date.now() - new Date(iso + "T00:00:00Z").getTime()) / 864e5);

function coverHtml(g) {
  if (g.image) return `<div class="cover"><img src="${esc(g.image)}" alt="" loading="lazy"></div>`;
  const h = hash(g.id) % 360;
  const bg = `linear-gradient(135deg, hsl(${h} 70% 45%), hsl(${(h + 60) % 360} 75% 32%))`;
  return `<div class="cover" style="background:${bg}" aria-hidden="true">${esc(initials(g.title))}</div>`;
}

function toast(msg) {
  const t = document.createElement("div");
  t.className = "toast"; t.textContent = msg; t.setAttribute("role", "status");
  document.body.append(t); setTimeout(() => t.remove(), 2200);
}

// ---------- stats ----------
function localStats() {
  const clicks = store.get("pi.localClicks", {}); // id -> [YYYY-MM-DD,...] (one per day)
  const mine = myRatings();
  const today = new Date().toISOString().slice(0, 10);
  const out = {};
  for (const g of state.games) {
    const days = clicks[g.id] || [];
    const trend = days.reduce((s, d) => s + Math.pow(TREND_DECAY, daysAgo(d)), 0);
    out[g.id] = {
      plays: days.length,
      trend,
      ratingSum: mine[g.id] || 0,
      ratingCount: mine[g.id] ? 1 : 0,
      likes: myLikes()[g.id] ? 1 : 0,
      today: days.includes(today),
    };
  }
  return out;
}

async function loadStats() {
  try {
    if (STATIC) throw new Error("no api on the static build");
    const r = await fetch(`${API}/stats`, { cache: "no-store", headers: { accept: "application/json" } });
    if (!r.ok || !(r.headers.get("content-type") || "").includes("json")) throw new Error("no api");
    state.stats = await r.json();
    state.live = true;
  } catch {
    state.stats = localStats();
    state.live = false;
  }
  $("#mode-note").textContent = state.live
    ? "Play counts are unique visitors per day sent from PlayIndex, not the games' own player totals."
    : STATIC
      ? "Plays, likes and ratings are saved in your browser only, so the charts reflect what you've played here."
      : "Preview mode: plays and ratings are saved in this browser only.";
}

const S = (id) => state.stats[id] || { plays: 0, trend: 0, ratingSum: 0, ratingCount: 0, likes: 0 };
// Games whose links failed the last checks are hidden until they work again.
const visibleGames = () => state.games.filter((g) => !S(g.id).down);
const bayes = (id) => { const s = S(id); return (PRIOR_MEAN * PRIOR_WEIGHT + s.ratingSum) / (PRIOR_WEIGHT + s.ratingCount); };
const avg = (id) => { const s = S(id); return s.ratingCount ? s.ratingSum / s.ratingCount : 0; };

// ---------- ranking ----------
const SORTS = {
  trending: (a, b) => S(b.id).trend - S(a.id).trend || b.added.localeCompare(a.added) || a.title.localeCompare(b.title),
  popular: (a, b) => S(b.id).plays - S(a.id).plays || bayes(b.id) - bayes(a.id),
  liked: (a, b) => (S(b.id).likes || 0) - (S(a.id).likes || 0) || bayes(b.id) - bayes(a.id) || a.title.localeCompare(b.title),
  rated: (a, b) => bayes(b.id) - bayes(a.id) || S(b.id).ratingCount - S(a.id).ratingCount,
  new: (a, b) => b.added.localeCompare(a.added) || a.title.localeCompare(b.title),
  gems: (a, b) => bayes(b.id) - bayes(a.id),
};

function filtered() {
  const q = state.q.trim().toLowerCase();
  let list = visibleGames().filter((g) => {
    if (state.genres.size && !g.genres.some((x) => state.genres.has(x))) return false;
    if (state.mode && !g.modes.includes(state.mode)) return false;
    if (state.platform && !g.platforms.includes(state.platform)) return false;
    if (q) {
      const hay = [g.title, g.description, g.creator, ...g.genres, ...g.modes, ...g.tags].join(" ").toLowerCase();
      if (!hay.includes(q)) return false;
    }
    return true;
  });
  if (state.view === "gems") {
    // well rated (above the prior) but played less than the median game
    const plays = visibleGames().map((g) => S(g.id).plays).sort((a, b) => a - b);
    const median = plays[Math.floor(plays.length / 2)] || 0;
    list = list.filter((g) => S(g.id).ratingCount > 0 && avg(g.id) >= 4 && S(g.id).plays <= median);
  }
  return list.sort(SORTS[state.view]);
}

// ---------- rendering ----------
function starsHtml(g) {
  const mine = myRatings()[g.id] || 0;
  let html = `<div class="rate" role="group" aria-label="Rate ${esc(g.title)}">`;
  for (let i = 1; i <= 5; i++) {
    html += `<button type="button" class="${i <= mine ? "on" : ""}" data-rate="${i}" data-id="${esc(g.id)}" aria-label="${i} star${i > 1 ? "s" : ""}" aria-pressed="${i === mine}">★</button>`;
  }
  return html + "</div>";
}

function moveHtml(g, rank, prevRank) {
  if (!prevRank) return "";
  const s = S(g.id);
  if (!s.trend && !s.trendPrev) return ""; // no activity: nothing to report
  if (!s.trendPrev) return `<span class="move up" title="New on the chart today">NEW</span>`;
  const d = prevRank - rank;
  if (d > 0) return `<span class="move up" title="Up ${d} since yesterday">▲${d}</span>`;
  if (d < 0) return `<span class="move down" title="Down ${-d} since yesterday">▼${-d}</span>`;
  return "";
}

function cardHtml(g, rank, prevRank) {
  const s = S(g.id);
  const url = esc(safeUrl(g.url));
  const rating = s.ratingCount ? `<b>${avg(g.id).toFixed(1)}</b> ★ <span>(${fmt(s.ratingCount)})</span>` : "Not rated yet";
  const open = `href="${url}" target="_blank" rel="noopener noreferrer" data-play="${esc(g.id)}"`;
  return `<li class="card">
    <span class="rank ${rank === 1 ? "top1" : ""}" aria-label="Rank ${rank}">#${rank}${moveHtml(g, rank, prevRank)}</span>
    <a class="cover-link" ${open} tabindex="-1" aria-hidden="true">${coverHtml(g)}</a>
    <div class="card-body">
      <h3><a ${open}>${esc(g.title)} <span class="ext" aria-label="(opens external site in a new tab)">↗</span></a></h3>
      ${g.creator ? `<small class="muted">by ${esc(g.creator)}</small>` : ""}
      <p class="desc">${esc(g.description)}</p>
      <div class="tags">${[...g.genres, ...g.modes, ...g.tags].map((t) => `<span class="tag">${esc(t)}</span>`).join("")}</div>
      <div class="stats"><span>▶ <b>${fmt(s.plays)}</b> play${s.plays === 1 ? "" : "s"}</span><span>${rating}</span>
        <button type="button" class="like-mini ${myLikes()[g.id] ? "on" : ""}" data-like="${esc(g.id)}" aria-pressed="${!!myLikes()[g.id]}" aria-label="Like ${esc(g.title)}">${myLikes()[g.id] ? "♥" : "♡"} ${fmt(s.likes || 0)}</button></div>
    </div>
    <div class="card-foot">
      ${starsHtml(g)}
      <a class="btn" ${open}>Play ↗</a>
    </div>
    <div class="card-meta">
      <small class="muted">Opens ${esc(new URL(safeUrl(g.url), location.href).hostname)}</small>
      <span class="meta-links">${state.live || STATIC ? `${g.embed ? `<a class="details" href="game/${encodeURIComponent(g.id)}/#play">▶ Play here</a>` : ""}<a class="details" href="game/${encodeURIComponent(g.id)}">Details</a>` : ""}<button class="linklike report" type="button" data-report="${esc(g.id)}">Report</button></span>
    </div>
  </li>`;
}

function renderSuggestions() {
  const hist = history().filter((id) => state.games.some((g) => g.id === id));
  const box = $("#suggest");
  if (!hist.length || state.games.length < 2) { box.hidden = true; return; }
  const last = state.games.find((g) => g.id === hist[0]);
  const played = new Set(hist);
  const traits = (g) => new Set([...g.genres, ...g.modes, ...g.tags]);
  const base = traits(last);
  const scored = visibleGames()
    .filter((g) => g.id !== last.id)
    .map((g) => {
      const t = traits(g);
      const overlap = [...t].filter((x) => base.has(x)).length;
      return { g, score: overlap * 2 + (played.has(g.id) ? -1 : 1) + bayes(g.id) / 5 };
    })
    .filter((x) => x.score > 1)
    .sort((a, b) => b.score - a.score)
    .slice(0, 6);
  if (!scored.length) { box.hidden = true; return; }
  $("#suggest-title").textContent = `Because you played ${last.title}`;
  $("#suggest-row").innerHTML = scored.map(({ g }) => {
    const url = esc(safeUrl(g.url));
    return `<a class="mini" href="${url}" target="_blank" rel="noopener noreferrer" data-play="${esc(g.id)}">
      ${coverHtml(g)}<span><strong>${esc(g.title)} ↗</strong><small>${esc(g.genres.join(" · "))}</small></span></a>`;
  }).join("");
  box.hidden = false;
}

// Yesterday's trending rank, so cards can show ▲/▼ like a chart.
function prevTrendingRanks() {
  const sorted = visibleGames().sort((a, b) =>
    (S(b.id).trendPrev || 0) - (S(a.id).trendPrev || 0) || b.added.localeCompare(a.added) || a.title.localeCompare(b.title));
  return new Map(sorted.map((g, i) => [g.id, i + 1]));
}

function renderPicks() {
  const picks = visibleGames().filter((g) => g.featured);
  const showing = picks.length && !state.q && !state.genres.size && !state.mode && !state.platform;
  $("#picks").hidden = !showing;
  if (!showing) return;
  $("#picks-row").innerHTML = picks.map((g) => {
    const url = esc(safeUrl(g.url));
    return `<a class="mini" href="${url}" target="_blank" rel="noopener noreferrer" data-play="${esc(g.id)}">
      ${coverHtml(g)}<span><strong>${esc(g.title)} ↗</strong><small>${esc(g.genres.join(" · "))}</small></span></a>`;
  }).join("");
}

function render() {
  const list = filtered();
  const unfiltered = !state.q && !state.genres.size && !state.mode && !state.platform;
  const prev = state.view === "trending" && unfiltered && state.live ? prevTrendingRanks() : null;
  const shown = list.slice(0, state.limit);
  $("#grid").innerHTML = shown.map((g, i) => cardHtml(g, i + 1, prev && prev.get(g.id))).join("");
  $("#empty").hidden = list.length > 0;
  $("#more").hidden = list.length <= state.limit;
  $("#more").textContent = `Show more (${list.length - shown.length} left)`;
  const labels = { trending: "Trending this week", popular: "Most played", rated: "Top rated", new: "Newest additions", gems: "Hidden gems: highly rated, less played", liked: "Most liked" };
  $("#meta").textContent = `${labels[state.view]} · ${list.length} game${list.length === 1 ? "" : "s"}`;
  renderPicks();
  renderSuggestions();
}

function buildFilters() {
  const uniq = (key) => [...new Set(state.games.flatMap((g) => g[key]))].sort();
  const count = (x) => state.games.filter((g) => g.genres.includes(x)).length;
  $("#genres").innerHTML = uniq("genres").map((x) => `<button type="button" class="chip" aria-pressed="false" data-genre="${esc(x)}">${esc(x)} <span class="count">${count(x)}</span></button>`).join("");
  for (const [sel, key] of [["#f-mode", "modes"], ["#f-platform", "platforms"]]) {
    $(sel).insertAdjacentHTML("beforeend", uniq(key).map((x) => `<option>${esc(x)}</option>`).join(""));
  }
}

// ---------- actions ----------
async function post(path, body) {
  const r = await fetch(`${API}/${path}`, { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify(body) });
  if (!r.ok) throw new Error((await r.json().catch(() => ({}))).error || "Request failed");
  return r.json().catch(() => ({}));
}

function recordPlay(id) {
  const h = history().filter((x) => x !== id); h.unshift(id); store.set("pi.history", h.slice(0, 20));
  if (state.live) {
    const blob = new Blob([JSON.stringify({ id })], { type: "application/json" });
    if (!navigator.sendBeacon?.(`${API}/click`, blob)) post("click", { id }).catch(() => {});
  } else {
    const today = new Date().toISOString().slice(0, 10);
    const clicks = store.get("pi.localClicks", {});
    const days = clicks[id] || [];
    if (!days.includes(today)) days.push(today);
    clicks[id] = days; store.set("pi.localClicks", clicks);
    state.stats = localStats();
  }
  setTimeout(render, 300); // refresh counts after the new tab opens
}

async function rate(id, stars) {
  const mine = myRatings(); const prev = mine[id];
  mine[id] = stars; store.set("pi.myRatings", mine);
  if (state.live) {
    try {
      await post("rate", { id, stars });
      const s = S(id);
      // reflect the change locally until the next stats refresh
      s.ratingSum += stars - (prev || 0); s.ratingCount += prev ? 0 : 1;
      state.stats[id] = s;
    } catch (e) { toast("Couldn't save your rating. Try again."); return; }
  } else {
    state.stats = localStats();
  }
  toast(`You rated it ${stars} ★`);
  render();
}

function wireDialog(dialog, onSend) {
  const form = $("form", dialog);
  const status = $(".form-status", form);
  form.addEventListener("submit", async (e) => {
    if (e.submitter?.value !== "send") return; // cancel closes normally
    e.preventDefault();
    if (!form.reportValidity()) return;
    status.className = "form-status"; status.textContent = "Sending…";
    try {
      await onSend(Object.fromEntries(new FormData(form)));
      status.textContent = "Thanks! We'll take a look.";
      setTimeout(() => { dialog.close(); form.reset(); status.textContent = ""; }, 1200);
    } catch (err) {
      status.className = "form-status err"; status.textContent = err.message;
    }
  });
}

async function toggleLike(id) {
  const liked = myLikes();
  const now = !liked[id];
  if (now) liked[id] = 1; else delete liked[id];
  if (state.live) {
    try {
      const r = await post("like", { id, liked: now });
      state.stats[id] = { ...S(id), likes: r.likes ?? S(id).likes };
    } catch { toast("Couldn't save your like. Try again."); return; }
    store.set("pi.liked", liked);
  } else {
    store.set("pi.liked", liked);
    state.stats = localStats();
  }
  render();
}

let reportId = null;
function openReport(id, reason) {
  reportId = id;
  const g = state.games.find((x) => x.id === id);
  $("#report-game").textContent = g ? `${g.title} · ${new URL(safeUrl(g.url)).hostname}` : "Any listing: tell us which game below.";
  if (reason) $("#report-form").reason.value = reason;
  $("#report-dialog").showModal();
}

function bind() {
  document.addEventListener("click", (e) => {
    const play = e.target.closest("[data-play]");
    if (play) { recordPlay(play.dataset.play); return; } // default action opens the new tab
    const lk = e.target.closest("[data-like]");
    if (lk) { toggleLike(lk.dataset.like); return; }
    const r = e.target.closest("[data-rate]");
    if (r) { rate(r.dataset.id, Number(r.dataset.rate)); return; }
    const rep = e.target.closest("[data-report]");
    if (rep) { openReport(rep.dataset.report); return; }
    const chip = e.target.closest("[data-genre]");
    if (chip) {
      const g = chip.dataset.genre;
      state.genres.has(g) ? state.genres.delete(g) : state.genres.add(g);
      chip.setAttribute("aria-pressed", state.genres.has(g));
      state.limit = PAGE;
      render();
    }
  });
  // middle-click / ctrl-click still count as a play
  document.addEventListener("auxclick", (e) => {
    const play = e.button === 1 && e.target.closest("[data-play]");
    if (play) recordPlay(play.dataset.play);
  });

  for (const tab of document.querySelectorAll("[data-view]")) {
    tab.addEventListener("click", () => {
      state.view = tab.dataset.view;
      document.querySelectorAll("[data-view]").forEach((t) => t.setAttribute("aria-selected", t === tab));
      store.set("pi.view", state.view);
      render();
    });
  }
  $("#q").addEventListener("input", (e) => { state.q = e.target.value; state.limit = PAGE; render(); });
  $("#f-mode").addEventListener("change", (e) => { state.mode = e.target.value; state.limit = PAGE; render(); });
  $("#f-platform").addEventListener("change", (e) => { state.platform = e.target.value; state.limit = PAGE; render(); });
  $("#more").addEventListener("click", () => { state.limit += PAGE; render(); });
  for (const b of document.querySelectorAll("[data-try]")) {
    b.addEventListener("click", () => { $("#q").value = state.q = b.dataset.try; state.limit = PAGE; render(); });
  }
  $("#clear").addEventListener("click", () => {
    state.q = ""; state.mode = ""; state.platform = ""; state.genres.clear();
    $("#q").value = ""; $("#f-mode").value = ""; $("#f-platform").value = "";
    document.querySelectorAll("[data-genre]").forEach((c) => c.setAttribute("aria-pressed", "false"));
    render();
  });

  const openSubmit = () => $("#submit-dialog").showModal();
  $("#submit-open").addEventListener("click", openSubmit);
  $("#submit-open-2").addEventListener("click", openSubmit);
  $("#removal-open").addEventListener("click", () => openReport(null, "removal"));

  wireDialog($("#submit-dialog"), async (data) => {
    if (!state.live) throw new Error(STATIC ? "Submitting games isn't available on this version of the site yet." : "Submissions need the live site (the API isn't reachable in preview mode).");
    await post("submit", data);
  });
  wireDialog($("#report-dialog"), async (data) => {
    if (!state.live) throw new Error(STATIC ? "Reports aren't available on this version of the site yet." : "Reports need the live site (the API isn't reachable in preview mode).");
    await post("report", { id: reportId, ...data });
  });
}

async function init() {
  const saved = store.get("pi.view", "trending");
  if (SORTS[saved]) {
    state.view = saved;
    document.querySelectorAll("[data-view]").forEach((t) => t.setAttribute("aria-selected", t.dataset.view === saved));
  }
  try {
    state.games = await (await fetch("games.json")).json();
  } catch {
    $("#meta").textContent = "Couldn't load the game list. Please refresh.";
    return;
  }
  for (const g of state.games) { g.genres ||= []; g.modes ||= []; g.platforms ||= []; g.tags ||= []; g.added ||= "2000-01-01"; }
  buildFilters();
  bind();
  await loadStats();
  render();
  if (state.live || STATIC) {
    // Genre pages come from the Worker or the static build; plain previews have none.
    const genres = [...new Set(state.games.flatMap((g) => g.genres))].sort();
    const slug = (x) => x.toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-|-$/g, "");
    $("#genre-links").innerHTML = `Charts: <a href="genres">All genres</a> · ` +
      genres.map((x) => `<a href="genre/${esc(slug(x))}">${esc(x)}</a>`).join(" · ");
    $("#top-nav").hidden = false;
  }
  // Links from game pages: /?report=<id>, /?report=removal, /?submit=1
  const qs = new URLSearchParams(location.search);
  if (qs.get("submit")) $("#submit-dialog").showModal();
  const rep = qs.get("report");
  if (rep) openReport(rep === "removal" ? null : (state.games.some((g) => g.id === rep) ? rep : null), rep === "removal" ? "removal" : "broken");
}

init();
