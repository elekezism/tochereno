#!/usr/bin/env node
// Captures screenshots, a cover and a gameplay GIF for games already in
// public/games.json, and checks whether each can be played inside PlayIndex.
// Descriptions and other listing fields are left as they are.
//
//   npm run capture-media -- --missing            every game without a cover yet
//   npm run capture-media -- dots-good zeldamon   just these games
//   npm run capture-media -- --all --redo         every game, replacing old media
//   npm run capture-media -- --embed-only --all   only re-check "Play here"
//
// Options: --limit <n> (stop after n games), --seconds <n> (play time, default 10),
//          --commit (git-commit after each game), --dry-run (write nothing).

import fs from "node:fs/promises";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { execFileSync } from "node:child_process";
import { captureGame, pickScreenshots, buildGif, saveMedia, checkEmbed, bestCoverIndex, log } from "./add-game.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(here, "..");
const GAMES_JSON = path.join(ROOT, "public", "games.json");
const MEDIA_DIR = path.join(ROOT, "public", "media");

const argv = process.argv.slice(2);
const flag = (f) => argv.includes(`--${f}`);
const val = (f, d) => { const i = argv.indexOf(`--${f}`); return i >= 0 ? argv[i + 1] : d; };
const valued = new Set(["limit", "seconds"]);
const ids = argv.filter((a, i) => !a.startsWith("--") && !valued.has(argv[i - 1]?.slice(2)));

async function main() {
  const games = JSON.parse(await fs.readFile(GAMES_JSON, "utf8"));
  let targets;
  if (ids.length) {
    targets = ids.map((id) => games.find((g) => g.id === id) || (console.error(`✖ No game with id "${id}"`), process.exit(1)));
  } else if (flag("all")) targets = games;
  else if (flag("missing")) targets = games.filter((g) => !g.image);
  else {
    console.error("Say which games: ids, --missing or --all. See the top of tools/capture-media.mjs.");
    process.exit(1);
  }
  if (!flag("redo") && !flag("embed-only")) targets = targets.filter((g) => !g.image || ids.includes(g.id));
  targets = targets.slice(0, Number(val("limit", targets.length)));
  log(`${targets.length} game(s) to process`);

  const save = () => (flag("dry-run") ? null : fs.writeFile(GAMES_JSON, JSON.stringify(games, null, 2) + "\n"));
  const results = { media: 0, skipped: [], embed: 0 };

  for (const [n, g] of targets.entries()) {
    console.log(`\n[${n + 1}/${targets.length}] ${g.title}  ${g.url}`);
    const changed = [];
    try {
      const e = await checkEmbed(g.url);
      if (g.embed !== e.embed) changed.push("embed");
      g.embed = e.embed;
      if (e.embed) results.embed++;
      log(e.embed ? "Can be played on PlayIndex" : `New tab only (${e.reason})`);

      if (!flag("embed-only")) {
        const { frames } = await captureGame(g.url, { seconds: Number(val("seconds", 10)) });
        const { shots, motion, blank } = await pickScreenshots(frames);
        if (blank || !shots.length) {
          results.skipped.push(`${g.id}: every frame was blank`);
          log("Skipped media: every captured frame was blank");
        } else if (shots.length === 1 && motion < 0.5) {
          // One still frame after all the retries: almost always a loading screen.
          results.skipped.push(`${g.id}: never got past its loading screen`);
          log("Skipped media: the game never got past its loading screen");
        } else {
          // A GIF of a screen that barely moves (a loading or title screen) adds nothing.
          const gif = motion >= 1 ? await buildGif(frames) : null;
          const outDir = path.join(MEDIA_DIR, g.id);
          if (!flag("dry-run")) {
            await fs.rm(outDir, { recursive: true, force: true });
            await saveMedia(outDir, shots, await bestCoverIndex(shots), gif);
          }
          g.image = `/media/${g.id}/cover.webp`;
          g.screenshots = shots.map((_, i) => `/media/${g.id}/shot-${i + 1}.webp`);
          if (gif) g.preview = `/media/${g.id}/preview.gif`; else delete g.preview;
          g.mediaBy = "bot";
          changed.push("media");
          results.media++;
          log(`Saved ${shots.length} screenshot(s)${gif ? " and a GIF" : ""} (motion ${motion.toFixed(1)})`);
        }
      }
    } catch (e) {
      results.skipped.push(`${g.id}: ${e.message.split("\n")[0]}`);
      log(`Failed: ${e.message.split("\n")[0]}`);
    }
    if (changed.length) {
      await save();
      if (flag("commit") && !flag("dry-run")) {
        const files = [path.relative(ROOT, GAMES_JSON)];
        if (changed.includes("media")) files.push(path.relative(ROOT, path.join(MEDIA_DIR, g.id)));
        execFileSync("git", ["add", ...files], { cwd: ROOT, stdio: "inherit" });
        execFileSync("git", ["commit", "-q", "-m", `Media for ${g.title} (capture-media bot)`], { cwd: ROOT, stdio: "inherit" });
      }
    }
  }

  console.log(`\nDone: media for ${results.media}, ${results.embed} can be played on PlayIndex, ${results.skipped.length} skipped.`);
  for (const s of results.skipped) console.log(`  - ${s}`);
}

main().catch((e) => { console.error(e); process.exit(1); });
