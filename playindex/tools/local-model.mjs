// Runs a small vision language model on this computer with Ollama
// (https://ollama.com), only for as long as the add-game command needs it.
//
//   const model = await startLocalModel({ model: "gemma3:4b" });
//   const json = await model.chatJson({ system, prompt, images, schema });
//   await model.stop();
//
// - If Ollama isn't already running, starts `ollama serve` and stops it again
//   in stop(). If it was already running (e.g. you started it), it's left alone.
// - Downloads the model the first time (a few GB, once).
// - Asks with keep_alive: 0 so the model is unloaded from memory right after
//   the answer, even when the server was already running.

import { spawn, execFileSync } from "node:child_process";

const HOST = (process.env.OLLAMA_HOST || "http://127.0.0.1:11434").replace(/\/+$/, "").replace(/^(?!https?:\/\/)/, "http://");
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function up() {
  try {
    const r = await fetch(`${HOST}/api/version`, { signal: AbortSignal.timeout(1500) });
    return r.ok;
  } catch { return false; }
}

function ollamaBinary() {
  if (process.env.OLLAMA_BIN) return process.env.OLLAMA_BIN;
  const candidates = process.platform === "win32"
    ? ["ollama", `${process.env.LOCALAPPDATA}\\Programs\\Ollama\\ollama.exe`]
    : ["ollama", "/usr/local/bin/ollama", "/usr/bin/ollama", "/Applications/Ollama.app/Contents/Resources/ollama"];
  for (const c of candidates) {
    try { execFileSync(c, ["--version"], { stdio: "ignore" }); return c; } catch { /* next */ }
  }
  return null;
}

export async function startLocalModel({ model, log = console.log } = {}) {
  let child = null;
  if (!(await up())) {
    const bin = ollamaBinary();
    if (!bin) {
      throw new Error("Ollama isn't installed. Get it from https://ollama.com/download (or set OLLAMA_BIN to its path), then run the command again.");
    }
    log("Starting the local model server (Ollama)…");
    child = spawn(bin, ["serve"], { stdio: "ignore", env: { ...process.env, OLLAMA_KEEP_ALIVE: "0" } });
    child.on("error", () => {});
    for (let i = 0; i < 60 && !(await up()); i++) await sleep(500);
    if (!(await up())) { child.kill(); throw new Error("Ollama didn't start within 30 s."); }
  }

  const stop = async () => {
    // Unload the model from memory, then stop the server if we started it.
    await fetch(`${HOST}/api/generate`, { method: "POST", body: JSON.stringify({ model, keep_alive: 0 }) }).catch(() => {});
    if (child) {
      child.kill();
      for (let i = 0; i < 20 && (await up()); i++) await sleep(250);
      log("Stopped the local model server.");
    }
  };

  try {
    // Download the model on first use.
    const tags = await (await fetch(`${HOST}/api/tags`)).json();
    const have = (tags.models || []).some((m) => m.name === model || m.name === `${model}:latest`);
    if (!have) {
      log(`Downloading ${model} (first run only, a few GB)…`);
      const r = await fetch(`${HOST}/api/pull`, { method: "POST", body: JSON.stringify({ model, stream: true }) });
      if (!r.ok) throw new Error(`Couldn't download ${model}: HTTP ${r.status}`);
      let lastPct = -10, buf = "";
      const decoder = new TextDecoder();
      for await (const chunk of r.body) {
        buf += decoder.decode(chunk, { stream: true });
        let nl;
        while ((nl = buf.indexOf("\n")) >= 0) {
          const line = buf.slice(0, nl).trim(); buf = buf.slice(nl + 1);
          if (!line) continue;
          const ev = JSON.parse(line);
          if (ev.error) throw new Error(`Couldn't download ${model}: ${ev.error}`);
          if (ev.total && ev.completed) {
            const pct = Math.floor((ev.completed / ev.total) * 100);
            if (pct >= lastPct + 10) { lastPct = pct; log(`  ${pct}%`); }
          }
        }
      }
    }
  } catch (e) {
    await stop();
    throw e;
  }

  async function chatJson({ system, prompt, images = [], schema, temperature = 0.2 }) {
    const r = await fetch(`${HOST}/api/chat`, {
      method: "POST",
      body: JSON.stringify({
        model,
        stream: false,
        keep_alive: 0,
        format: schema,            // Ollama constrains the output to this JSON schema
        options: { temperature, num_ctx: 8192 },
        messages: [
          { role: "system", content: system },
          { role: "user", content: prompt, images },   // images: base64 strings
        ],
      }),
      signal: AbortSignal.timeout(15 * 60 * 1000),  // slow PCs without a GPU can take minutes
    });
    if (!r.ok) throw new Error(`The local model failed: HTTP ${r.status} ${(await r.text()).slice(0, 300)}`);
    const data = await r.json();
    let out;
    try { out = JSON.parse(data.message?.content ?? ""); }
    catch { throw new Error(`The local model didn't return valid JSON: ${(data.message?.content ?? "").slice(0, 200)}`); }
    return { json: out, stats: { inTokens: data.prompt_eval_count, outTokens: data.eval_count, seconds: Math.round((data.total_duration || 0) / 1e9) } };
  }

  return { chatJson, stop, startedServer: !!child };
}
