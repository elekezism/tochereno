# PlayIndex

A directory of browser games, ranked by plays and player ratings. Clicking a game opens the creator's own site in a new tab. PlayIndex never hosts or embeds games.

```
public/        static files (index.html, styles.css, app.js, page.js, games.json)
src/worker.js  Cloudflare Worker: API routes + page routing
src/pages.js   server-rendered HTML for game pages, genre charts, sitemap
schema.sql     D1 database tables
```

## Pages
| URL | What |
|---|---|
| `/` | Rankings (Trending, Most played, Top rated, New, Hidden gems), filters, editor's picks |
| `/game/<id>` | One page per game: description, Play button, live plays/rating, chart positions, "More like this" |
| `/genre/<genre>` | "Top RPG web games"-style chart for each genre |
| `/genres` | All genre charts |
| `/games-like/<id>` | "Games like X": up to 12 similar games |
| `/badge/<id>.svg` | Embeddable badge showing the game's best current standing (#N Trending, #N in a genre, or ★ rating). Each game page has copy-paste embed code for its developer |
| `/sitemap.xml`, `/robots.txt` | Generated from `games.json` automatically. Submit the sitemap in Google Search Console after deploying |

Game and genre pages are built by the Worker as real HTML, with titles, descriptions, canonical links and schema.org data, so search engines can index them. A game's own page is the place for internal links; its cover and Play buttons still open the game itself in a new tab.

## Adding or editing games
Edit `public/games.json`. Each entry:

```json
{
  "id": "unique-slug",
  "title": "Game Title",
  "url": "https://the-game-site.com/",
  "description": "One or two sentences.",
  "genres": ["RPG"], "modes": ["Single-player"], "platforms": ["Desktop", "Mobile"],
  "tags": ["Pixel art"], "added": "2026-12-05",
  "creator": "optional", "image": "optional screenshot URL or covers/slug.png",
  "featured": true,          // optional: shows in the Editor's picks row
  "source": "PixelPicked"    // optional: where the listing was found
}
```
45 games are browser demos hosted on PixelPicked (`source: "PixelPicked"`), so their links open pixelpicked.com/play/…
Their descriptions are our own wording. Don't hotlink PixelPicked's cover images; ask the developers for screenshots instead.
Genre chips and filter menus are built from these fields automatically. Without an `image`, a card gets a coloured cover with the game's initials.

## How rankings work
- **Play:** one per visitor, per game, per day, counted when they click through. Visitors are identified by a salted hash, never a stored IP.
- **Trending:** plays from the last 14 days, each day worth 15 % less than the day after it.
- **Top rated:** Bayesian average (prior 3.5 ★ worth 5 votes), so one 5-star vote can't top the chart.
- **Rank arrows:** on Trending, ▲/▼ compares today's rank with the end of yesterday. NEW marks a game's first day on the chart.
- **Most liked:** ♥ likes, one per visitor, can be undone.
- **Hidden gems:** averaging 4 ★ or more, with plays at or below the median.
- **Suggestions:** "Because you played X" matches genre, mode and tag overlap. The visitor's history stays in their browser.

## Dead-link check
A scheduled job (`triggers.crons` in `wrangler.jsonc`, every 6 hours) checks up to 40 game links per run, oldest-checked first. That keeps it under the free plan's 50 outbound requests per run, and every game is still checked at least daily.
- **Broken:** a network error, a timeout, 404/410 or a 5xx.
- **Neither pass nor fail:** 401/403/429, which usually mean the site blocks bots.
- **Hidden:** after **2 failures in a row** a game disappears from the home page, charts and suggestions. Its own page stays up with a notice.
- **Back:** the next successful check returns it automatically.

```bash
npx wrangler d1 execute playindex --remote --command "SELECT * FROM link_health WHERE fails > 0"
```
Test it locally with `npx wrangler dev --test-scheduled`, then `curl "http://localhost:8787/__scheduled?cron=23+*/6+*+*+*"`.

## Preview without a backend
Serve `public/` with any static server (e.g. `python3 -m http.server`). With no API, the site runs in preview mode: plays and ratings are kept in that browser only, and the submit and report forms are turned off. Game and genre pages need the Worker (`npm run db:init:local` then `npm run dev`), so their links are hidden in preview mode.

## Deploy (Cloudflare Workers + D1, free tier is plenty)
```bash
cd playindex
npx wrangler login
npx wrangler d1 create playindex          # paste the printed database_id into wrangler.jsonc
npx wrangler d1 execute playindex --remote --file=schema.sql   # safe to re-run: adds new tables only
npx wrangler secret put VOTER_SALT        # any long random string
npx wrangler deploy
```
Test locally first with `npx wrangler d1 execute playindex --local --file=schema.sql` and then `npx wrangler dev`.

## Reviewing submissions and reports
```bash
npx wrangler d1 execute playindex --remote --command "SELECT * FROM submissions WHERE status='pending'"
npx wrangler d1 execute playindex --remote --command "SELECT * FROM reports ORDER BY created DESC LIMIT 50"
```
To approve a submission, add it to `games.json` and redeploy.
