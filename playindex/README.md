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

## The listing bot: add a game from its link
`tools/add-game.mjs` opens a game in a headless browser, plays it for a few seconds, and publishes a listing.
The writing is done by a **small language model running on your own PC** with [Ollama](https://ollama.com):
no API key, no cost per game, and nothing leaves your computer except visiting the game itself.

1. **Plays it.** Loads the page, waits for loading to finish, clicks through consent popups and start screens
   ("Play", "Continue to game"…; never sign-in, buy, install or share buttons), then presses keys and clicks
   inside the game area while recording. If the screen hardly moves it waits and tries again (up to twice).
2. **Captures media.** Up to 4 distinct screenshots (blank and duplicate frames dropped), a cover image and a
   short gameplay GIF (fits in 480×480, about 1 MB), saved as `public/media/<id>/`.
3. **Writes the listing with the local model.** Starts Ollama, sends it 3 screenshots and the page text. The
   model checks it's a real, working, safe game and writes the title, short and long description, how to play,
   genres (from our list), modes, platforms and tags. Its answer is forced into a fixed JSON format, then tidied
   (over-long text trimmed, duplicates removed).
4. **Publishes.** Adds the entry to `public/games.json` (`addedBy: "bot"`). Its page at `/game/<id>` shows the
   About text, How to play, the GIF and the screenshots.

If anything looks wrong (not a game, broken, unsafe, low confidence, the game never visibly started) nothing is published:
the media and the draft listing go to `.bot-review/<id>/` and the bot exits with code 2.

### The model only runs while you add a game
- If Ollama isn't running, the bot starts it (`ollama serve`), and stops it when the listing is written,
  also on errors and Ctrl+C.
- The model is loaded only for the one question and unloaded straight after (`keep_alive: 0`), so its memory is freed.
- If Ollama was already running (you started it), the bot leaves the server alone but still unloads the model.
- Ollama's installer on Windows and macOS starts it at login. To keep it off until you add a game, turn that off:
  Windows: Task Manager → Startup apps → Ollama → Disable. macOS: System Settings → General → Login Items → remove Ollama.
  Linux: `sudo systemctl disable --now ollama`.

### Setup (once)
```sh
# 1. Install Ollama from https://ollama.com/download
# 2. Install the bot
cd playindex
npm install
npx playwright install chromium
```
The first run downloads the model (gemma3:4b, about 3.3 GB). It needs about 6 GB of free memory.
Without a graphics card one game takes about 1–5 minutes; with one, seconds.

### Add a game
```sh
npm run add-game -- https://example.com/my-game            # add it
npm run add-game -- https://example.com/my-game --dry-run  # look first, publish nothing
```
Options: `--model <name>` (any Ollama vision model, e.g. `qwen2.5vl:3b` for slower PCs or `gemma3:12b` for better
writing if you have the memory; or set `PLAYINDEX_MODEL`), `--featured`, `--commit` (git commit the result),
`--force` (publish even if flagged for review, except non-games and unsafe pages), `--id <slug>`, `--seconds <n>` (play
time, default 10), and `--no-ai --title … --genres "A,B" --description …` to skip the model and write the listing yourself.

Small models make more mistakes than big ones. Read the new page before you deploy, and fix `public/games.json` by hand if needed.

**From GitHub instead of your PC:** Actions → **Add a game** → Run workflow and paste the link. The workflow installs
Ollama on GitHub's machine just for that run, runs the bot, commits the new game and pushes (the model download is
cached between runs). With a `CLOUDFLARE_API_TOKEN` secret it also deploys. If the bot holds a game back, download
the `bot-review` artifact from the run.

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

## Screenshots for listed games
`tools/capture-media.mjs` gives games that are already listed a cover, screenshots and a gameplay GIF, using the same
browser bot as `add-game` (it loads the game, clicks through start screens and plays for a few seconds). Descriptions
and other fields are not touched.

```sh
npm run capture-media -- --missing              # every game without a cover yet
npm run capture-media -- dots-good zeldamon     # just these
npm run capture-media -- --all --redo           # replace everything
```
Wide games are cropped to a 16:9 cover; tall, phone-shaped games are shown whole over a blurred copy of themselves.
If every frame was blank the game is skipped, and a GIF is only made when the screen actually moved.

On GitHub: Actions → **Capture game media** → Run workflow (choose "missing", "all" or some game ids). It commits the
media and republishes the site. It also runs every Monday for games that still have no cover.

## Play here (games inside PlayIndex)
Game pages show a **▶ Play here** button when the game's site allows being shown inside another site. The game then
runs in a player on the page (with Fullscreen, "Open on its site" and Close), and nothing loads until the visitor
presses the button. The frame is sandboxed: the game can run, save and open its own links in new tabs, but can't
navigate or redirect PlayIndex.

Whether a game allows it is tested, not guessed: the bots load each game in a frame on a blank test page and check that
it appears and stays put (the result is stored as `embed: true/false` in games.json). Sites that forbid framing (with
`X-Frame-Options` or `Content-Security-Policy: frame-ancestors`) are respected and keep the "Play now ↗" new-tab button.
PixelPicked only lets its own sites embed its play pages, so those games open in a new tab.
`add-game` checks new games automatically; re-check everything with `npm run capture-media -- --all --embed-only`.

## GitHub Pages (static version)
The site is published to GitHub Pages at **https://elekezism.github.io/tochereno/**.
`npm run build:static` pre-renders every game, games-like and genre page into `dist/` with the same templates the Worker
uses. GitHub Pages has no server, so this version differs from the Cloudflare one:

- Play counts, likes and ratings are kept in each visitor's browser, not shared. The home page charts show what that
  visitor has played; game pages leave out play counts, chart positions and the ranking badge.
- Submitting games and reporting problems are turned off (they need the API).
- The automatic dead-link check doesn't run (it's a Cloudflare scheduled job).

`.github/workflows/pages.yml` builds the site and pushes it to the `gh-pages` branch whenever `playindex/` changes on
`main` or on the `claude/great-shannon-7lbgbj` branch, and the "Add a game" workflow republishes after adding a game.

**One-time setup:** in the repository on GitHub, go to **Settings → Pages → Build and deployment**, set Source to
**Deploy from a branch**, and pick **gh-pages** and **/ (root)**. GitHub Pages on a private repository needs a paid
GitHub plan (Pro, Team or Enterprise); on the free plan, make the repository public first.

Custom domain: add it under Settings → Pages, then set repository variables `SITE_BASE` to `/` and `SITE_ORIGIN` to
`https://your.domain`, so links and the sitemap point at it.

To look at the build locally: `npm run build:static -- --base "" && npx serve dist` (or any static server).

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
