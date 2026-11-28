"""Score the trained model on the generated test set and the hand-written real set.

    python eval.py                     # evaluates ./out/merged
    python eval.py --model path/to/model --show 20

Works with a Hugging Face model folder. To check the final GGUF file instead, use
`python eval.py --gguf toche-assistant-q8_0.gguf` (needs llama-cpp-python).
"""
from __future__ import annotations

import argparse
import json
import time
from pathlib import Path

from common import messages_for, parse_output, score

HERE = Path(__file__).parent


def load(path):
    with open(path, encoding="utf-8") as f:
        return [json.loads(l) for l in f if l.strip()]


def hf_generator(model_dir: str, batch: int):
    import torch
    from transformers import AutoModelForCausalLM, AutoTokenizer

    device = "cuda" if torch.cuda.is_available() else "cpu"
    tok = AutoTokenizer.from_pretrained(model_dir)
    tok.padding_side = "left"
    model = AutoModelForCausalLM.from_pretrained(model_dir, dtype=torch.float16 if device == "cuda" else torch.float32).to(device).eval()

    def generate(messages: list[str]) -> list[str]:
        outs = []
        for i in range(0, len(messages), batch):
            prompts = [tok.apply_chat_template(messages_for(m), tokenize=False, add_generation_prompt=True) for m in messages[i : i + batch]]
            enc = tok(prompts, return_tensors="pt", padding=True, add_special_tokens=False).to(device)
            with torch.no_grad():
                gen = model.generate(**enc, max_new_tokens=200, do_sample=False, pad_token_id=tok.pad_token_id or tok.eos_token_id)
            outs += tok.batch_decode(gen[:, enc["input_ids"].shape[1]:], skip_special_tokens=True)
        return outs

    return generate


def gguf_generator(path: str):
    from llama_cpp import Llama

    llm = Llama(model_path=path, n_ctx=512, verbose=False)

    def generate(messages: list[str]) -> list[str]:
        return [llm.create_chat_completion(messages=messages_for(m), temperature=0, max_tokens=200)["choices"][0]["message"]["content"] for m in messages]

    return generate


def report(name: str, rows: list[dict], preds: list[str], show: int):
    scores = [score(parse_output(p), r["output"]) for p, r in zip(preds, rows)]
    n = len(scores)
    print(f"\n== {name}: {n} messages")
    for key in ("valid", "types", "exact"):
        print(f"  {key:6s} {sum(s[key] for s in scores) / n:6.1%}")
    print(f"  fields {sum(s['fields'] for s in scores) / n:6.1%}")
    misses = [(r, p) for r, p, s in zip(rows, preds, scores) if not s["exact"]]
    for r, p in misses[:show]:
        print(f"\n  MESSAGE  {r['message']}\n  EXPECTED {json.dumps(r['output'])}\n  GOT      {p.strip()}")
    return sum(s["exact"] for s in scores) / n


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--model", default=str(HERE / "out" / "merged"))
    ap.add_argument("--gguf", default="")
    ap.add_argument("--batch", type=int, default=32)
    ap.add_argument("--show", type=int, default=10, help="how many wrong answers to print per set")
    ap.add_argument("--test-limit", type=int, default=600)
    args = ap.parse_args()

    generate = gguf_generator(args.gguf) if args.gguf else hf_generator(args.model, args.batch)
    data = HERE.parent / "data"
    t0 = time.time()
    real = load(data / "real_eval.jsonl")
    real_acc = report("hand-written real messages", real, generate([r["message"] for r in real]), args.show)
    test = load(data / "test.jsonl")[: args.test_limit]
    test_acc = report("generated test set", test, generate([r["message"] for r in test]), args.show)
    print(f"\nexact match: real {real_acc:.1%}, generated {test_acc:.1%}  ({time.time() - t0:.0f}s)")


if __name__ == "__main__":
    main()
