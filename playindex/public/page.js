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

function toast(msg) {
  const t = document.createElement("div");
  t.className = "toast"; t.textContent = msg; t.setAttribute("role", "status");
  document.body.append(t); setTimeout(() => t.remove(), 2200);
}

function recordPlay(id) {
  const h = store.get("pi.history", []).filter((x) => x !== id);
  h.unshift(id); store.set("pi.history", h.slice(0, 20));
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
  try {
    const r = await fetch("/api/rate", { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ id, stars }) });
    if (!r.ok) throw new Error();
  } catch {
    toast("Couldn't save your rating. Try again.");
    return;
  }
  const mine = store.get("pi.myRatings", {});
  mine[id] = stars; store.set("pi.myRatings", mine);
  paintStars(id);
  toast(`You rated it ${stars} ★`);
}

document.addEventListener("click", (e) => {
  const play = e.target.closest("[data-play]");
  if (play) { recordPlay(play.dataset.play); return; }
  const r = e.target.closest("[data-rate]");
  if (r) rate(r.dataset.id, Number(r.dataset.rate));
});
document.addEventListener("auxclick", (e) => {
  const play = e.button === 1 && e.target.closest("[data-play]");
  if (play) recordPlay(play.dataset.play);
});

document.querySelectorAll("[data-rate-group]").forEach((g) => paintStars(g.dataset.rateGroup));
