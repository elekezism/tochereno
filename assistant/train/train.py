"""Fine-tune a small model (default Qwen2.5-0.5B-Instruct) with LoRA to turn chat
messages into TOCHE Ops actions, then merge the LoRA into a standalone model.

    python train.py                      # uses ../data/train.jsonl, writes ./out/
    python train.py --epochs 3 --batch 4 # smaller batch for GPUs with < 8 GB
    Re-running after a crash or power cut resumes from out/checkpoint.pt (--fresh starts over).

Output: out/adapter (LoRA weights) and out/merged (full model, used by eval.py and
the GGUF export).
"""
from __future__ import annotations

import argparse
import json
import math
import random
import time
from pathlib import Path

import torch
from peft import LoraConfig, get_peft_model
from transformers import AutoModelForCausalLM, AutoTokenizer, get_cosine_schedule_with_warmup

from common import BASE_MODEL, messages_for, to_target

HERE = Path(__file__).parent


def load_rows(path: Path) -> list[dict]:
    with open(path, encoding="utf-8") as f:
        return [json.loads(line) for line in f if line.strip()]


def encode(tok, row: dict, max_len: int) -> dict | None:
    msgs = messages_for(row["message"])
    prompt = tok.apply_chat_template(msgs, tokenize=False, add_generation_prompt=True)
    full = tok.apply_chat_template(msgs + [{"role": "assistant", "content": to_target(row["output"])}], tokenize=False)
    if not full.startswith(prompt):
        raise RuntimeError("Chat template does not extend the prompt; cannot mask the prompt tokens.")
    p_ids = tok(prompt, add_special_tokens=False)["input_ids"]
    f_ids = tok(full, add_special_tokens=False)["input_ids"]
    if len(f_ids) > max_len:
        return None
    labels = [-100] * len(p_ids) + f_ids[len(p_ids):]  # learn only the answer
    return {"input_ids": f_ids, "labels": labels}


def batches(items: list[dict], size: int, pad_id: int, shuffle: bool):
    order = list(range(len(items)))
    if shuffle:
        random.shuffle(order)
    for i in range(0, len(order), size):
        chunk = [items[j] for j in order[i : i + size]]
        n = max(len(c["input_ids"]) for c in chunk)
        ids = torch.full((len(chunk), n), pad_id)
        labels = torch.full((len(chunk), n), -100)
        mask = torch.zeros((len(chunk), n), dtype=torch.long)
        for r, c in enumerate(chunk):
            L = len(c["input_ids"])
            ids[r, :L] = torch.tensor(c["input_ids"])
            labels[r, :L] = torch.tensor(c["labels"])
            mask[r, :L] = 1
        yield ids, labels, mask


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default=BASE_MODEL, help="Hugging Face model id or local folder")
    ap.add_argument("--train", default=str(HERE.parent / "data" / "train.jsonl"))
    ap.add_argument("--valid", default=str(HERE.parent / "data" / "test.jsonl"))
    ap.add_argument("--out", default=str(HERE / "out"))
    ap.add_argument("--epochs", type=float, default=2)
    ap.add_argument("--batch", type=int, default=8)
    ap.add_argument("--lr", type=float, default=2e-4)
    ap.add_argument("--rank", type=int, default=32)
    ap.add_argument("--max-len", type=int, default=256)
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--limit", type=int, default=0, help="use only N training rows (quick test)")
    ap.add_argument("--fresh", action="store_true", help="ignore out/checkpoint.pt and start over")
    ap.add_argument("--ckpt-every", type=int, default=250)
    ap.add_argument("--no-grad-ckpt", action="store_true", help="faster but needs much more GPU memory")
    ap.add_argument("--gpu-mem", type=float, default=0.8, help="share of GPU memory PyTorch may use")
    ap.add_argument("--stop-at", type=int, default=0, help="(testing) exit after this step, as if the power went off")
    args = ap.parse_args()

    random.seed(args.seed)
    torch.manual_seed(args.seed)
    device = "cuda" if torch.cuda.is_available() else "cpu"
    if device == "cpu":
        print("WARNING: no CUDA GPU found - training on CPU will be very slow. Check your PyTorch install (see README).")
    else:
        print(f"GPU: {torch.cuda.get_device_name(0)}")
        # Training needs ~5-9 GB, but PyTorch's cache grows until the card is full; on Windows the
        # driver then spills into system RAM instead of failing, and steps get ~10x slower. A cap
        # makes PyTorch reuse its cache instead.
        torch.cuda.set_per_process_memory_fraction(args.gpu_mem, 0)
    use_bf16 = device == "cuda" and torch.cuda.is_bf16_supported()
    dtype = torch.bfloat16 if use_bf16 else (torch.float16 if device == "cuda" else torch.float32)

    tok = AutoTokenizer.from_pretrained(args.base)
    pad_id = tok.pad_token_id if tok.pad_token_id is not None else tok.eos_token_id
    model = AutoModelForCausalLM.from_pretrained(args.base, dtype=torch.float32)  # LoRA trains in fp32, runs under autocast
    model.config.use_cache = False
    model = get_peft_model(model, LoraConfig(
        r=args.rank, lora_alpha=args.rank * 2, lora_dropout=0.05, task_type="CAUSAL_LM",
        target_modules=["q_proj", "k_proj", "v_proj", "o_proj", "gate_proj", "up_proj", "down_proj"]))
    if not args.no_grad_ckpt:
        # Recompute activations in the backward pass instead of storing them: far less GPU
        # memory (a 16 GB card otherwise fills, spills into system RAM and runs ~10x slower).
        model.gradient_checkpointing_enable(gradient_checkpointing_kwargs={"use_reentrant": False})
        model.enable_input_require_grads()
    model.print_trainable_parameters()
    model.to(device)

    rows = load_rows(Path(args.train))
    if args.limit:
        rows = rows[: args.limit]
    train = [e for e in (encode(tok, r, args.max_len) for r in rows) if e]
    valid = [e for e in (encode(tok, r, args.max_len) for r in load_rows(Path(args.valid))[:300]) if e]
    print(f"{len(train)} training rows, {len(valid)} validation rows (skipped {len(rows) - len(train)} too long)")

    steps_per_epoch = math.ceil(len(train) / args.batch)
    total = max(1, int(steps_per_epoch * args.epochs))
    opt = torch.optim.AdamW([p for p in model.parameters() if p.requires_grad], lr=args.lr, weight_decay=0.0)
    sched = get_cosine_schedule_with_warmup(opt, max(1, total // 20), total)
    scaler = torch.amp.GradScaler("cuda", enabled=(dtype == torch.float16))

    def run(ids, labels, mask):
        with torch.autocast(device_type=device, dtype=dtype, enabled=device == "cuda"):
            return model(input_ids=ids.to(device), attention_mask=mask.to(device), labels=labels.to(device)).loss

    @torch.no_grad()
    def evaluate():
        model.eval()
        losses = [run(*b).item() for b in batches(valid, args.batch, pad_id, shuffle=False)]
        model.train()
        if device == "cuda":
            # Give cached blocks back: on Windows a full GPU spills into shared system memory and
            # training slows ~10x (seen after the first validation pass at batch 16 on 16 GB).
            torch.cuda.empty_cache()
        return sum(losses) / max(1, len(losses))

    # Checkpoint every --ckpt-every steps so a crash or power cut resumes instead of starting over.
    ckpt = Path(args.out) / "checkpoint.pt"
    step, t0, running = 0, time.time(), 0.0
    if ckpt.exists() and not args.fresh:
        state = torch.load(ckpt, map_location="cpu", weights_only=False)
        if state.get("total") == total:
            model.load_state_dict(state["lora"], strict=False)
            opt.load_state_dict(state["opt"])
            sched.load_state_dict(state["sched"])
            step, running = state["step"], state["running"]
            random.seed(args.seed + step)
            print(f"resuming from step {step}/{total} ({ckpt})")
        else:
            print("checkpoint is for a different run length; starting over")

    def save_checkpoint():
        ckpt.parent.mkdir(parents=True, exist_ok=True)
        lora = {k: v.detach().cpu() for k, v in model.state_dict().items() if "lora_" in k}
        tmp = ckpt.with_suffix(".tmp")
        torch.save({"lora": lora, "opt": opt.state_dict(), "sched": sched.state_dict(), "step": step,
                    "running": running, "total": total}, tmp)
        tmp.replace(ckpt)  # never leave a half-written checkpoint

    print(f"training {total} steps ({args.epochs} epochs, batch {args.batch}) on {device}")
    model.train()
    while step < total:
        for b in batches(train, args.batch, pad_id, shuffle=True):
            loss = run(*b)
            scaler.scale(loss).backward()
            scaler.unscale_(opt)
            torch.nn.utils.clip_grad_norm_(model.parameters(), 1.0)
            scaler.step(opt)
            scaler.update()
            opt.zero_grad(set_to_none=True)
            sched.step()
            step += 1
            running = 0.9 * running + 0.1 * loss.item() if step > 1 else loss.item()
            if step % 25 == 0 or step == total:
                mem = f"  gpu {torch.cuda.max_memory_allocated() / 2**30:.1f}/{torch.cuda.memory_reserved() / 2**30:.1f} GB" if device == "cuda" else ""
                print(f"step {step}/{total}  loss {running:.4f}  {time.time() - t0:.0f}s{mem}", flush=True)
            if step % max(1, steps_per_epoch // 2) == 0:
                print(f"  validation loss {evaluate():.4f}", flush=True)
            if step % args.ckpt_every == 0 and step < total:
                save_checkpoint()
                if device == "cuda":
                    torch.cuda.empty_cache()  # keeps the GPU from slowly filling and spilling
            if args.stop_at and step == args.stop_at:
                raise SystemExit(f"stopped at step {step} (--stop-at)")
            if step >= total:
                break

    out = Path(args.out)
    model.save_pretrained(out / "adapter")
    print("merging LoRA into the base model...")
    merged = model.merge_and_unload().to(torch.float32).cpu()
    merged.config.use_cache = True
    merged.save_pretrained(out / "merged", safe_serialization=True)
    tok.save_pretrained(out / "merged")
    ckpt.unlink(missing_ok=True)  # finished: the next run starts fresh
    print(f"done in {time.time() - t0:.0f}s. Merged model: {out / 'merged'}")


if __name__ == "__main__":
    main()
