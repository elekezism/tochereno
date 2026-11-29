# TOCHE Ops assistant

A small language model that reads a chat message and fills in the web app:

- “spent $250 on materials at Lowe’s for Belinda’s gate” → expense on that project
- “Minh worked full day today” → 8 h on Minh’s timesheet and a block on the planner
- “new project Belinda’s gate, estimate $15000” → client Belinda + project worth $15,000
- “tra luong a Minh 7 ngay 1400” / “ứng a Hai 500” → wages or an advance on the Team page,
  which shows what each day-rate worker has earned, been paid and is still owed

How it fits together:

```
web app (tochereno.com/manage)  --message-->  free Hugging Face Space (this server)
        ^                                         runs the fine-tuned model on CPU
        |  actions JSON  <------------------------'
        '-- app matches names to your records, shows a card, saves only when you confirm
```

Only the message text leaves the browser. The model never sees your business data.

| Folder | What it is |
|---|---|
| `SCHEMA.md` | every action the model can output |
| `data/` | `generate.py` makes 12,000 practice messages (English + Vietnamese); `real_eval.jsonl` = 55 hand-written test messages |
| `train/` | fine-tuning (`train.py`), scoring (`eval.py`), one-click Windows script (`run_all.ps1`) |
| `server/` | the API for the free Hugging Face Space |

Base model: [Qwen2.5-0.5B-Instruct](https://huggingface.co/Qwen/Qwen2.5-0.5B-Instruct) (Apache-2.0, free for
commercial use). The trained file is about 530 MB and answers in roughly 1–3 seconds on a free CPU Space.

## 1. Train on your PC (Windows + NVIDIA GPU)

Needs: an NVIDIA GPU with 6 GB+ memory, a current NVIDIA driver, [Python 3.11](https://www.python.org/downloads/)
and [Git](https://git-scm.com/download/win).

```powershell
git clone https://github.com/elekezism/tochereno
cd tochereno\assistant\train
powershell -ExecutionPolicy Bypass -File run_all.ps1
```

This installs everything, generates the data, trains (about 15 minutes on an RTX 4060 Ti), prints a
score, and writes `model.gguf`. GPU with less than 8 GB? Use `run_all.ps1 --batch 4`.
Linux/WSL: run the same commands as in the script.

If the PC loses power or the run is stopped, just run `run_all.ps1` again: training saves a
checkpoint every 250 steps and carries on from the last one.

**Read the score.** `eval.py` prints exact-match accuracy on the 55 hand-written messages (from message 31 on,
they are real TOCHE entries and questions: day pay, advances, Vietnamese, client balances) and on 600 generated ones, plus the
messages it got wrong. Aim for 85 %+ on the real set. If a kind of message keeps failing, add
phrasings for it in `data/generate.py` and re-run.

## 2. Run it on the office PC (current setup)

Hugging Face now needs a paid PRO plan for Docker Spaces, so the model runs on the office PC and a
free Cloudflare Tunnel publishes it at **https://assistant.tochereno.com** (the app's default
address – nothing to paste in Settings).

What is already set up on the PC:

- `server/.venv` – Python with `llama-cpp-python==0.3.2` (newer prebuilt wheels crash on the
  i7-7700K: they use CPU instructions it doesn't have).
- `server/cloudflared.exe` and `C:\Users\<you>\.cloudflared\` (`cert.pem`, the tunnel's `.json`
  key, `config.yml`) – tunnel `toche-assistant` → `http://127.0.0.1:7860`. Keep those files private.

Start it (after a restart, or if the app says the PC is off):

```powershell
cd assistant\server
powershell -ExecutionPolicy Bypass -File start_pc.ps1
```

Make it start by itself when you sign in to Windows (one time):

```powershell
powershell -ExecutionPolicy Bypass -File start_pc.ps1 -Install
```

Check: https://assistant.tochereno.com/ should say `{"ok":true,...}`. Logs: `server/*.log`.
After retraining, run `start_pc.ps1` again so it loads the new `model.gguf`.

## 3. Alternative: Hugging Face Space (PRO plan)

With a PRO account: `..\train\.venv\Scripts\huggingface-cli login`, then
`..\train\.venv\Scripts\python deploy_space.py` (in `server/`) creates the Space and uploads the
server and model. Paste its `https://<name>-toche-assistant.hf.space` address into
**Settings → Assistant**.

## Good to know

- The assistant only works while the office PC is on and signed in. The app says so if it can't
  reach it.
- Every action is shown as a card; nothing is saved until you press **Confirm**. Names it can’t
  match (e.g. a new worker “Minh”) appear as “New team member: Minh” in a dropdown you can change.
- To improve it later: add phrasings to `data/generate.py` or real messages to `data/real_eval.jsonl`,
  re-run `run_all.ps1`, upload the new `model.gguf`.
- Local test of the server without a model: `cd server && MOCK_MODEL=1 uvicorn app:app`,
  tests: `pytest server/test_app.py`.
