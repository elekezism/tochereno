// Script for the server-rendered pages (/game/:id, /genre/:slug, /genres):
// counts plays when someone clicks through, and handles star ratings.
// Shares browser storage keys with app.js so history and ratings carry over.

const store = {
  get(key, fallback) {
    try { const v = localStorage.getItem(key); return v ? JSON.parse(v) : fallback; } catch { return fallback; }
  },
  set(key, value) {
    try { localStorage.setItem(key, JSON.stringify(value)); } catch { /* ignore */ }
  },
};

// Pre-rendered pages on a host without the API (GitHub Pages) carry this meta
// tag: likes and ratings are then kept in this browser only.
const STATIC = !!document.querySelector('meta[name="pi-static"]');

function toast(msg) {
  const t = document.createElement("div");
  t.className = "toast"; t.textContent = msg; t.setAttribute("role", "status");
  document.body.append(t); setTimeout(() => t.remove(), 2200);
}

function recordPlay(id) {
  const h = store.get("pi.history", []).filter((x) => x !== id);
  h.unshift(id); store.set("pi.history", h.slice(0, 20));
  if (STATIC) {
    // Same local play log the home page uses when there's no API.
    const today = new Date().toISOString().slice(0, 10);
    const clicks = store.get("pi.localClicks", {});
    const days = clicks[id] || [];
    if (!days.includes(today)) days.push(today);
    clicks[id] = days; store.set("pi.localClicks", clicks);
    return;
  }
  const blob = new Blob([JSON.stringify({ id })], { type: "application/json" });
  if (!navigator.sendBeacon?.("/api/click", blob)) {
    fetch("/api/click", { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ id }), keepalive: true }).catch(() => {});
  }
}

function paintStars(id) {
  const mine = store.get("pi.myRatings", {})[id] || 0;
  document.querySelectorAll(`[data-rate-group="${CSS.escape(id)}"] [data-rate]`).forEach((b) => {
    const n = Number(b.dataset.rate);
    b.classList.toggle("on", n <= mine);
    b.setAttribute("aria-pressed", String(n === mine));
  });
}

async function rate(id, stars) {
  if (!STATIC) try {
    const r = await fetch("/api/rate", { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ id, stars }) });
    if (!r.ok) throw new Error();
  } catch {
    toast("Couldn't save your rating. Try again.");
    return;
  }
  const mine = store.get("pi.myRatings", {});
  mine[id] = stars; store.set("pi.myRatings", mine);
  paintStars(id);
  toast(STATIC ? `Saved your ${stars} ★ on this device` : `You rated it ${stars} ★`);
}

function paintLike(id) {
  const on = !!store.get("pi.liked", {})[id];
  document.querySelectorAll(`[data-like="${CSS.escape(id)}"]`).forEach((b) => {
    b.classList.toggle("on", on);
    b.setAttribute("aria-pressed", String(on));
    b.textContent = on ? "♥ Liked" : "♡ Like";
  });
}

async function toggleLike(id) {
  const liked = store.get("pi.liked", {});
  const now = !liked[id];
  if (!STATIC) try {
    const r = await fetch("/api/like", { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ id, liked: now }) });
    if (!r.ok) throw new Error();
    const { likes } = await r.json();
    document.querySelectorAll(`[data-like-count="${CSS.escape(id)}"]`).forEach((el) => { el.textContent = likes; });
  } catch {
    toast("Couldn't save your like. Try again.");
    return;
  }
  if (now) liked[id] = 1; else delete liked[id];
  store.set("pi.liked", liked);
  paintLike(id);
}

async function copyFrom(sel, btn) {
  const el = document.querySelector(sel);
  if (!el) return;
  try { await navigator.clipboard.writeText(el.value); }
  catch { el.select(); document.execCommand?.("copy"); }
  btn.textContent = "Copied!"; setTimeout(() => { btn.textContent = "Copy"; }, 1500);
}

// ---------- in-page player ----------
function openPlayer(id) {
  const box = document.querySelector(`[data-player="${CSS.escape(id)}"]`);
  if (!box) return;
  const holder = box.querySelector(".player-frame");
  if (!holder.firstChild) {
    const f = document.createElement("iframe");
    f.src = box.dataset.src;
    f.title = box.getAttribute("aria-label") || "Game";
    f.allow = "autoplay; fullscreen; gamepad; clipboard-write; accelerometer; gyroscope; screen-wake-lock";
    f.allowFullscreen = true;
    f.referrerPolicy = "strict-origin-when-cross-origin";
    f.setAttribute("sandbox", "allow-scripts allow-same-origin allow-pointer-lock allow-forms allow-modals allow-popups allow-popups-to-escape-sandbox allow-orientation-lock allow-presentation");
    holder.append(f);
    recordPlay(id);
  }
  box.hidden = false;
  box.scrollIntoView({ behavior: "smooth", block: "start" });
  setTimeout(() => holder.firstChild?.focus(), 400);
}
function closePlayer(box) {
  box.querySelector(".player-frame").replaceChildren(); // stops the game and its sound
  box.hidden = true;
}

document.addEventListener("click", (e) => {
  const here = e.target.closest("[data-play-here]");
  if (here) { openPlayer(here.dataset.playHere); return; }
  const fs = e.target.closest("[data-player-fullscreen]");
  if (fs) { const box = fs.closest(".player"); (box.requestFullscreen || box.webkitRequestFullscreen)?.call(box); return; }
  const close = e.target.closest("[data-player-close]");
  if (close) { closePlayer(close.closest(".player")); return; }
  const play = e.target.closest("[data-play]");
  if (play) { recordPlay(play.dataset.play); return; }
  const lk = e.target.closest("[data-like]");
  if (lk) { toggleLike(lk.dataset.like); return; }
  const cp = e.target.closest("[data-copy]");
  if (cp) { copyFrom(cp.dataset.copy, cp); return; }
  const r = e.target.closest("[data-rate]");
  if (r) rate(r.dataset.id, Number(r.dataset.rate));
});
document.addEventListener("auxclick", (e) => {
  const play = e.button === 1 && e.target.closest("[data-play]");
  if (play) recordPlay(play.dataset.play);
});

document.querySelectorAll("[data-rate-group]").forEach((g) => paintStars(g.dataset.rateGroup));
document.querySelectorAll("[data-like]").forEach((b) => paintLike(b.dataset.like));

// /game/<id>/#play opens the player straight away (links from the home page).
if (location.hash === "#play") {
  const box = document.querySelector("[data-player]");
  if (box) openPlayer(box.dataset.player);
}
