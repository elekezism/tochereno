// Server-rendered pages: /game/:id, /genre/:slug, /genres, sitemap.xml, robots.txt.
// Real HTML (not built in the browser) so search engines can index every game.

const PRIOR_MEAN = 3.5;
const PRIOR_WEIGHT = 5;

export const esc = (s) =>
  String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
export const slugify = (s) => String(s).toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-|-$/g, "");
const safeUrl = (u) => { try { const x = new URL(u); return /^https?:$/.test(x.protocol) ? x.href : "#"; } catch { return "#"; } };
const host = (u) => { try { return new URL(u).hostname.replace(/^www\./, ""); } catch { return ""; } };
const fmt = (n) => (n >= 1e6 ? (n / 1e6).toFixed(1) + "M" : n >= 1e3 ? (n / 1e3).toFixed(1) + "k" : String(n));
const hash = (s) => { let h = 2166136261; for (const c of s) h = Math.imul(h ^ c.charCodeAt(0), 16777619); return h >>> 0; };
const initials = (t) => t.replace(/[^\p{L}\p{N} ]/gu, "").split(/\s+/).filter(Boolean).slice(0, 2).map((w) => w[0]).join("").toUpperCase();

// Static mode: pages pre-rendered for a host without a backend (GitHub Pages).
// There are no shared play counts, ratings or chart positions to show, so those
// are left out, and likes/ratings are kept in the visitor's browser by page.js.
let STATIC = false;
export function setStaticMode(on) { STATIC = !!on; }

const empty = { plays: 0, trend: 0, trendPrev: 0, ratingSum: 0, ratingCount: 0, likes: 0 };
const st = (stats, id) => stats[id] || empty;
const avg = (s) => (s.ratingCount ? s.ratingSum / s.ratingCount : 0);
const bayes = (s) => (PRIOR_MEAN * PRIOR_WEIGHT + s.ratingSum) / (PRIOR_WEIGHT + s.ratingCount);

// Same ordering as the home page's Trending tab.
export function trending(games, stats) {
  return [...games].sort((a, b) =>
    st(stats, b.id).trend - st(stats, a.id).trend || b.added.localeCompare(a.added) || a.title.localeCompare(b.title));
}

// Genre charts: activity first, then rating, then newest.
function genreChart(games, stats) {
  return [...games].sort((a, b) => {
    const A = st(stats, a.id), B = st(stats, b.id);
    return B.trend - A.trend || bayes(B) - bayes(A) || B.plays - A.plays || b.added.localeCompare(a.added) || a.title.localeCompare(b.title);
  });
}

export function similar(game, games, stats, n = 6) {
  const traits = (g) => new Set([...g.genres, ...g.modes, ...g.tags.filter((t) => !/^(Demo|On Android|On iOS|Fan game)$/.test(t))]);
  const base = traits(game);
  return games
    .filter((g) => g.id !== game.id)
    .map((g) => {
      const t = traits(g);
      const shared = [...t].filter((x) => base.has(x)).length;
      const sameGenre = g.genres.filter((x) => game.genres.includes(x)).length;
      return { g, score: shared + sameGenre * 2 + bayes(st(stats, g.id)) / 10 };
    })
    .filter((x) => x.score >= 2)
    .sort((a, b) => b.score - a.score || a.g.title.localeCompare(b.g.title))
    .slice(0, n)
    .map((x) => x.g);
}

export function genreList(games) {
  const counts = new Map();
  for (const g of games) for (const x of g.genres) counts.set(x, (counts.get(x) || 0) + 1);
  return [...counts].map(([name, count]) => ({ name, slug: slugify(name), count })).sort((a, b) => a.name.localeCompare(b.name));
}

function cover(g, cls = "cover") {
  if (g.image) return `<div class="${cls}"><img src="${esc(g.image)}" alt="" loading="lazy"></div>`;
  const h = hash(g.id) % 360;
  return `<div class="${cls}" style="background:linear-gradient(135deg,hsl(${h} 70% 45%),hsl(${(h + 60) % 360} 75% 32%))" aria-hidden="true">${esc(initials(g.title))}</div>`;
}

const playAttrs = (g) => `href="${esc(safeUrl(g.url))}" target="_blank" rel="noopener noreferrer" data-play="${esc(g.id)}"`;

function ratingText(s) {
  return s.ratingCount ? `<b>${avg(s).toFixed(1)}</b> ★ <span class="muted">(${fmt(s.ratingCount)} rating${s.ratingCount === 1 ? "" : "s"})</span>` : `<span class="muted">Not rated yet</span>`;
}

function layout({ title, description, canonical, body, jsonLd, origin, image }) {
  return `<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>${esc(title)}</title>
  <meta name="description" content="${esc(description)}">
  <link rel="canonical" href="${esc(canonical)}">
  <meta property="og:type" content="website">
  <meta property="og:site_name" content="PlayIndex">
  <meta property="og:title" content="${esc(title)}">
  <meta property="og:description" content="${esc(description)}">
  <meta property="og:url" content="${esc(canonical)}">
  ${image ? `<meta property="og:image" content="${esc(new URL(image, origin).href)}">` : ""}
  <meta name="twitter:card" content="summary">
  ${STATIC ? `<meta name="pi-static" content="1">` : ""}
  <link rel="icon" href="/favicon.svg" type="image/svg+xml">
  <link rel="stylesheet" href="/styles.css">
  ${jsonLd ? `<script type="application/ld+json">${JSON.stringify(jsonLd).replace(/</g, "\\u003c")}</script>` : ""}
</head>
<body>
  <header class="site-header slim">
    <div class="wrap header-row">
      <a class="logo" href="/" aria-label="PlayIndex home">
        <svg viewBox="0 0 32 32" aria-hidden="true"><rect width="32" height="32" rx="8"/><path d="M12 9l11 7-11 7z"/></svg>
        <span>Play<b>Index</b></span>
      </a>
      <nav class="top-nav"><a href="/">Rankings</a><a href="/genres">Genres</a></nav>
    </div>
  </header>
  <main class="wrap page">
${body}
  </main>
  <footer class="site-footer">
    <div class="wrap">
      <p class="disclaimer"><strong>Disclaimer.</strong> PlayIndex is an independent directory of third-party web games. We do not host, own, operate or endorse any game listed here. Every game opens on its creator's own website or on the platform that hosts it, and its content, safety, availability and data practices are the sole responsibility of its owner. PlayIndex accepts no responsibility for those games or sites. All trademarks belong to their respective owners.</p>
      <p class="footer-links">Own a listed game and want it changed or removed? <a href="/?report=removal">Request removal</a> · <a href="/?submit=1">Submit a game</a></p>
    </div>
  </footer>
  <script src="/page.js" type="module"></script>
</body>
</html>`;
}

function rowCard(g, rank, stats, extra = "") {
  const s = st(stats, g.id);
  return `<li class="row-card">
    <span class="row-rank">${rank}</span>
    <a class="row-cover" ${playAttrs(g)} tabindex="-1" aria-hidden="true">${cover(g, "cover")}</a>
    <div class="row-main">
      <h3><a href="/game/${esc(g.id)}">${esc(g.title)}</a></h3>
      <p class="muted">${esc(g.genres.join(" · "))}${g.creator ? ` · by ${esc(g.creator)}` : ""}</p>
      ${STATIC ? (g.description ? `<p class="row-stats">${esc(g.description)}</p>` : "") : `<p class="row-stats">▶ <b>${fmt(s.plays)}</b> play${s.plays === 1 ? "" : "s"} · ${ratingText(s)}${s.likes ? ` · ♥ <b>${fmt(s.likes)}</b>` : ""}${extra}</p>`}
    </div>
    <a class="btn" ${playAttrs(g)}>Play ↗</a>
  </li>`;
}

const canonicalFor = (origin, g) => `${origin}/game/${encodeURIComponent(g.id)}`;

// In-page player for games whose sites allow being framed (g.embed, set by the
// bots after a real test). Nothing loads until the visitor presses Play here.
// The sandbox lets the game run, keep its saves and open its own links in new
// tabs, but not navigate or redirect PlayIndex itself.
function playerSection(g, where) {
  return `<section class="player" id="play" data-player="${esc(g.id)}" data-src="${esc(safeUrl(g.url))}" hidden aria-label="${esc(g.title)} player">
      <div class="player-bar">
        <span class="small muted">Playing <b>${esc(g.title)}</b> from ${esc(where)}. The game and its content belong to its creator.</span>
        <span class="player-actions">
          <button type="button" class="btn btn-ghost" data-player-fullscreen>⛶ Fullscreen</button>
          <a class="btn btn-ghost" ${playAttrs(g)}>Open on ${esc(where)} ↗</a>
          <button type="button" class="btn btn-ghost" data-player-close aria-label="Close the player">✕</button>
        </span>
      </div>
      <div class="player-frame"></div>
    </section>`;
}

// Long description, how-to-play, gameplay GIF and screenshots (written and
// captured by tools/add-game.mjs). Shows nothing for games without them.
function aboutSection(g) {
  const paras = String(g.about || "").split(/\n{2,}/).map((p) => p.trim()).filter(Boolean);
  const shots = (g.screenshots || []).filter(Boolean);
  if (!paras.length && !g.howToPlay && !g.preview && !shots.length) return "";
  return `<section class="section about">
      <h2>${paras.length || g.howToPlay ? `About ${esc(g.title)}` : "Gameplay"}</h2>
      <div class="about-grid">
        <div class="prose">
          ${paras.map((p) => `<p>${esc(p)}</p>`).join("")}
          ${g.howToPlay ? `<h3>How to play</h3><p>${esc(g.howToPlay)}</p>` : ""}
          ${!paras.length && !g.howToPlay ? `<p>${esc(g.description)}</p>` : ""}
          ${g.addedBy === "bot" ? `<p class="small muted">Description and media were made by our listing bot from a short play session${g.needsReview ? " and are waiting for a human check" : ""}. Spotted a mistake? <a href="/?report=${encodeURIComponent(g.id)}">Tell us</a>.</p>` : g.mediaBy === "bot" ? `<p class="small muted">Screenshots were captured by our bot during a short play session.</p>` : ""}
        </div>
        ${g.preview ? `<figure class="preview"><img src="${esc(g.preview)}" alt="Gameplay clip of ${esc(g.title)}" loading="lazy"><figcaption class="small muted">Gameplay</figcaption></figure>` : ""}
      </div>
      ${shots.length ? `<h3>Screenshots</h3>
      <ul class="shots">${shots.map((src, i) => `<li><a href="${esc(src)}" target="_blank" rel="noopener"><img src="${esc(src)}" alt="${esc(g.title)} screenshot ${i + 1}" loading="lazy"></a></li>`).join("")}</ul>` : ""}
    </section>`;
}

export function gamePage({ game: g, games, stats, origin }) {
  const s = st(stats, g.id);
  const overall = trending(games, stats).findIndex((x) => x.id === g.id) + 1; // 0 when hidden
  const genreRanks = g.genres.map((name) => {
    const list = genreChart(games.filter((x) => x.genres.includes(name)), stats);
    return { name, slug: slugify(name), rank: list.findIndex((x) => x.id === g.id) + 1, of: list.length };
  });
  const rankText = (r, of) => (r ? `#${r} <span class="muted">of ${of}</span>` : `<span class="muted">Hidden</span>`);
  const badgeUrl = `${origin}/badge/${encodeURIComponent(g.id)}.svg`;
  const embed = `<a href="${canonicalFor(origin, g)}"><img src="${badgeUrl}" alt="${g.title} on PlayIndex" height="40"></a>`;
  const more = similar(g, games, stats);
  const where = host(g.url);
  const canonical = `${origin}/game/${encodeURIComponent(g.id)}`;
  const description = `Play ${g.title} free in your browser. ${g.description}`.slice(0, 300);
  const jsonLd = {
    "@context": "https://schema.org",
    "@type": "VideoGame",
    name: g.title,
    description: g.description,
    url: canonical,
    genre: g.genres,
    playMode: g.modes.map((m) => (m === "Multiplayer" ? "MultiPlayer" : m === "Single-player" ? "SinglePlayer" : m)),
    gamePlatform: ["Web browser", ...g.platforms],
    sameAs: safeUrl(g.url),
    ...(g.creator ? { author: { "@type": "Organization", name: g.creator } } : {}),
    ...(s.ratingCount >= 3 ? { aggregateRating: { "@type": "AggregateRating", ratingValue: avg(s).toFixed(1), ratingCount: s.ratingCount, bestRating: 5, worstRating: 1 } } : {}),
  };
  const body = `
    <nav class="crumbs" aria-label="Breadcrumb"><a href="/">PlayIndex</a> › <a href="/genre/${esc(slugify(g.genres[0] || "games"))}">${esc(g.genres[0] || "Games")}</a> › <span>${esc(g.title)}</span></nav>
    ${s.down ? `<p class="notice" role="status">⚠️ Our recent checks couldn't reach this game${s.lastOk ? ` (last seen working ${esc(s.lastOk.slice(0, 10))})` : ""}, so it's hidden from the charts for now. It may be temporarily offline. It comes back automatically once it's reachable again.</p>` : ""}
    <article class="game-hero">
      <a class="game-cover" ${playAttrs(g)} tabindex="-1" aria-hidden="true">${cover(g, "cover")}</a>
      <div class="game-info">
        <h1>${esc(g.title)}</h1>
        ${g.creator ? `<p class="muted">by ${esc(g.creator)}</p>` : ""}
        <p class="lead">${esc(g.description)}</p>
        <div class="tags">${[...g.genres.map((x) => `<a class="tag" href="/genre/${esc(slugify(x))}">${esc(x)}</a>`), ...[...g.modes, ...g.platforms, ...g.tags].map((t) => `<span class="tag">${esc(t)}</span>`)].join("")}</div>
        <div class="play-row">
          ${g.embed
            ? `<button type="button" class="btn btn-big" data-play-here="${esc(g.id)}">▶ Play here</button>
          <a class="btn btn-ghost" ${playAttrs(g)}>Open on ${esc(where)} ↗</a>`
            : `<a class="btn btn-big" ${playAttrs(g)}>Play now ↗</a>
          <span class="muted small">Opens <b>${esc(where)}</b> in a new tab${g.source ? ` · hosted by ${esc(g.source)}` : ""}</span>`}
        </div>
        ${STATIC ? "" : `<dl class="facts">
          <div><dt>Trending</dt><dd>${rankText(overall, games.length)}</dd></div>
          <div><dt>Plays</dt><dd>${fmt(s.plays)}</dd></div>
          <div><dt>Rating</dt><dd>${ratingText(s)}</dd></div>
          <div><dt>Likes</dt><dd data-like-count="${esc(g.id)}">${fmt(s.likes)}</dd></div>
          ${genreRanks.map((r) => `<div><dt><a href="/genre/${esc(r.slug)}">${esc(r.name)}</a></dt><dd>${rankText(r.rank, r.of)}</dd></div>`).join("")}
        </dl>`}
        <div class="rate-row">
          <button type="button" class="like-btn" data-like="${esc(g.id)}" aria-pressed="false">♡ Like</button>
          <span class="muted small">${STATIC ? "Your rating (kept on this device):" : "Played it? Rate it:"}</span>
          <div class="rate" role="group" aria-label="Rate ${esc(g.title)}" data-rate-group="${esc(g.id)}">
            ${[1, 2, 3, 4, 5].map((i) => `<button type="button" data-rate="${i}" data-id="${esc(g.id)}" aria-label="${i} star${i > 1 ? "s" : ""}">★</button>`).join("")}
          </div>
          <a class="small report-link" href="/?report=${encodeURIComponent(g.id)}">Report a problem</a>
        </div>
      </div>
    </article>
    ${g.embed ? playerSection(g, where) : ""}
    ${aboutSection(g)}
    ${more.length ? `<section class="section">
      <div class="section-head"><h2>More like ${esc(g.title)}</h2><a href="/games-like/${esc(g.id)}">See all games like ${esc(g.title)} →</a></div>
      <ol class="rows">${more.map((x, i) => rowCard(x, i + 1, stats)).join("")}</ol>
    </section>` : ""}
    <section class="section">
      <h2>Browse by genre</h2>
      <div class="chips">${genreList(games).map((x) => `<a class="chip" href="/genre/${esc(x.slug)}">${esc(x.name)} <span class="count">${x.count}</span></a>`).join("")}</div>
    </section>
    ${STATIC ? "" : `<section class="section dev-box">
      <h2>Made ${esc(g.title)}? Show off your ranking</h2>
      <p class="muted">Add this badge to your game's site. It updates by itself with your current PlayIndex chart position or rating.</p>
      <p><img src="/badge/${esc(encodeURIComponent(g.id))}.svg" alt="${esc(g.title)} on PlayIndex" height="40"></p>
      <label class="small muted" for="embed-code">Embed code</label>
      <div class="embed-row">
        <textarea id="embed-code" rows="2" readonly>${esc(embed)}</textarea>
        <button type="button" class="btn btn-ghost" data-copy="#embed-code">Copy</button>
      </div>
      <p class="small muted">Need to change your listing? <a href="/?report=${encodeURIComponent(g.id)}">Contact us</a>.</p>
    </section>`}`;
  return layout({ title: `${g.title}: play free in your browser | PlayIndex`, description, canonical, body, jsonLd, origin, image: g.image });
}

export function genrePage({ genre, games, stats, origin }) {
  const list = genreChart(games.filter((g) => g.genres.includes(genre.name)), stats);
  const canonical = `${origin}/genre/${genre.slug}`;
  const title = `Top ${genre.name} web games: free to play in your browser | PlayIndex`;
  const description = `The ${list.length} best ${genre.name.toLowerCase()} games you can play free in your browser${STATIC ? "" : ", ranked by PlayIndex players"}. No download needed.`;
  const jsonLd = {
    "@context": "https://schema.org",
    "@type": "ItemList",
    name: `Top ${genre.name} web games`,
    itemListElement: list.map((g, i) => ({ "@type": "ListItem", position: i + 1, url: `${origin}/game/${encodeURIComponent(g.id)}`, name: g.title })),
  };
  const body = `
    <nav class="crumbs" aria-label="Breadcrumb"><a href="/">PlayIndex</a> › <a href="/genres">Genres</a> › <span>${esc(genre.name)}</span></nav>
    <header class="page-head">
      <h1>Top ${esc(genre.name)} web games</h1>
      <p class="muted">${list.length} free ${esc(genre.name.toLowerCase())} game${list.length === 1 ? "" : "s"} you can play in your browser, ${STATIC ? "newest first" : "ranked by recent plays and player ratings"}.</p>
    </header>
    <ol class="rows">${list.map((g, i) => rowCard(g, i + 1, stats)).join("")}</ol>
    <section class="section">
      <h2>Other genres</h2>
      <div class="chips">${genreList(games).filter((x) => x.slug !== genre.slug).map((x) => `<a class="chip" href="/genre/${esc(x.slug)}">${esc(x.name)} <span class="count">${x.count}</span></a>`).join("")}</div>
    </section>`;
  return layout({ title, description, canonical, body, jsonLd, origin });
}

export function gamesLikePage({ game: g, games, stats, origin }) {
  const list = similar(g, games, stats, 12);
  const canonical = `${origin}/games-like/${encodeURIComponent(g.id)}`;
  const title = `Games like ${g.title}: ${list.length} free browser games to play | PlayIndex`;
  const description = `Enjoyed ${g.title}? Here are ${list.length} similar ${g.genres.slice(0, 2).join(" and ").toLowerCase()} games you can play free in your browser.`;
  const jsonLd = {
    "@context": "https://schema.org",
    "@type": "ItemList",
    name: `Games like ${g.title}`,
    itemListElement: list.map((x, i) => ({ "@type": "ListItem", position: i + 1, url: canonicalFor(origin, x), name: x.title })),
  };
  const body = `
    <nav class="crumbs" aria-label="Breadcrumb"><a href="/">PlayIndex</a> › <a href="/game/${esc(g.id)}">${esc(g.title)}</a> › <span>Games like it</span></nav>
    <header class="page-head">
      <h1>Games like ${esc(g.title)}</h1>
      <p class="muted">If you liked ${esc(g.title)} (${esc(g.genres.join(", "))}), try these. They're picked by shared genres, play style and tags${STATIC ? "" : ", then ranked by player ratings"}.</p>
    </header>
    ${list.length ? `<ol class="rows">${list.map((x, i) => rowCard(x, i + 1, stats)).join("")}</ol>` : `<p class="muted">We don't have any close matches yet. <a href="/genres">Browse by genre</a> instead.</p>`}
    <p class="section"><a class="btn btn-ghost" href="/game/${esc(g.id)}">← Back to ${esc(g.title)}</a></p>`;
  return layout({ title, description, canonical, body, jsonLd, origin });
}

// Embeddable SVG badge: shows the best standing the game currently has.
export function badgeSvg({ game: g, games, stats }) {
  const s = st(stats, g.id);
  let label = "Play on PlayIndex";
  const overall = trending(games, stats).findIndex((x) => x.id === g.id) + 1;
  const genreBest = g.genres
    .map((name) => ({ name, rank: genreChart(games.filter((x) => x.genres.includes(name)), stats).findIndex((x) => x.id === g.id) + 1 }))
    .filter((x) => x.rank > 0)
    .sort((a, b) => a.rank - b.rank)[0];
  if (s.trend > 0 && overall > 0 && overall <= 10) label = `#${overall} Trending`;
  else if (s.trend > 0 && genreBest && genreBest.rank <= 3) label = `#${genreBest.rank} in ${genreBest.name}`;
  else if (s.ratingCount >= 3) label = `★ ${avg(s).toFixed(1)} rated`;
  const left = "PlayIndex";
  const charW = 7.2;
  const lw = Math.round(left.length * charW + 40);
  const rw = Math.round(label.length * charW + 24);
  const w = lw + rw;
  const caption = label === "Play on PlayIndex" ? `Play ${g.title} on PlayIndex` : `${g.title}: ${label} on PlayIndex`;
  return `<svg xmlns="http://www.w3.org/2000/svg" width="${w}" height="40" viewBox="0 0 ${w} 40" role="img" aria-label="${esc(caption)}">
  <title>${esc(caption)}</title>
  <rect width="${w}" height="40" rx="9" fill="#151722"/>
  <rect width="${lw}" height="40" rx="9" fill="#7c5cff"/>
  <rect x="${lw - 9}" width="9" height="40" fill="#7c5cff"/>
  <rect x="12" y="11" width="18" height="18" rx="4" fill="#fff"/>
  <path d="M18 15l7 5-7 5z" fill="#7c5cff"/>
  <g font-family="system-ui,-apple-system,Segoe UI,Roboto,sans-serif" font-size="13" font-weight="700">
    <text x="36" y="25" fill="#fff">${left}</text>
    <text x="${lw + 12}" y="25" fill="#eef0f8">${esc(label)}</text>
  </g>
</svg>`;
}

export function genresPage({ games, stats, origin }) {
  const genres = genreList(games);
  const body = `
    <nav class="crumbs" aria-label="Breadcrumb"><a href="/">PlayIndex</a> › <span>Genres</span></nav>
    <header class="page-head">
      <h1>Web game charts by genre</h1>
      <p class="muted">Pick a genre to see its top browser games.</p>
    </header>
    <ul class="genre-grid">${genres.map((x) => {
      const top = genreChart(games.filter((g) => g.genres.includes(x.name)), stats).slice(0, 3);
      return `<li><a class="genre-card" href="/genre/${esc(x.slug)}"><strong>${esc(x.name)}</strong><span class="muted">${x.count} game${x.count === 1 ? "" : "s"}</span><small>${top.map((g) => esc(g.title)).join(" · ")}</small></a></li>`;
    }).join("")}</ul>`;
  return layout({ title: "Web game charts by genre | PlayIndex", description: STATIC ? "Free browser games in every genre." : "Top free browser games in every genre, ranked by players.", canonical: `${origin}/genres`, body, origin });
}

export function notFoundPage({ origin, games }) {
  const body = `
    <header class="page-head">
      <h1>We couldn't find that page</h1>
      <p class="muted">The game may have been removed from the directory. <a href="/">Back to the rankings</a> or try a genre:</p>
    </header>
    <div class="chips">${genreList(games).map((x) => `<a class="chip" href="/genre/${esc(x.slug)}">${esc(x.name)}</a>`).join("")}</div>`;
  return layout({ title: "Not found | PlayIndex", description: "Page not found.", canonical: `${origin}/`, body, origin });
}

export function sitemap({ games, origin }) {
  const urls = [
    `${origin}/`,
    `${origin}/genres`,
    ...genreList(games).map((x) => `${origin}/genre/${x.slug}`),
    ...games.map((g) => `${origin}/game/${encodeURIComponent(g.id)}`),
    ...games.map((g) => `${origin}/games-like/${encodeURIComponent(g.id)}`),
  ];
  return `<?xml version="1.0" encoding="UTF-8"?>
<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">
${urls.map((u) => `  <url><loc>${esc(u)}</loc></url>`).join("\n")}
</urlset>
`;
}

export const robots = (origin) => `User-agent: *\nAllow: /\nDisallow: /api/\nSitemap: ${origin}/sitemap.xml\n`;
