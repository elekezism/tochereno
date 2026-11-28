"""Shared bits for training, evaluation and the server: prompt format and scoring."""
from __future__ import annotations

import json
import re

BASE_MODEL = "Qwen/Qwen2.5-0.5B-Instruct"

# Keep this short: every character is re-read by the model on each request, and the
# fine-tuning (not this prompt) is what teaches the output format.
SYSTEM_PROMPT = "You turn a contractor's chat message into TOCHE Ops actions. Reply with JSON only."


def messages_for(message: str) -> list[dict]:
    return [{"role": "system", "content": SYSTEM_PROMPT}, {"role": "user", "content": message}]


def _tidy_numbers(x):
    if isinstance(x, float) and x.is_integer():
        return int(x)
    if isinstance(x, dict):
        return {k: _tidy_numbers(v) for k, v in x.items()}
    if isinstance(x, list):
        return [_tidy_numbers(v) for v in x]
    return x


def to_target(output: dict) -> str:
    """Compact JSON the model is trained to produce (fewer tokens = faster on CPU)."""
    return json.dumps(_tidy_numbers(output), ensure_ascii=False, separators=(",", ":"))


def parse_output(text: str) -> dict | None:
    """Pull the first JSON object out of model text. Returns None if there isn't one."""
    text = text.strip()
    start = text.find("{")
    if start < 0:
        return None
    depth = 0
    for i, ch in enumerate(text[start:], start):
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                try:
                    obj = json.loads(text[start : i + 1])
                except json.JSONDecodeError:
                    return None
                return obj if isinstance(obj, dict) and isinstance(obj.get("actions"), list) else None
    return None


def _norm_value(v):
    if isinstance(v, (int, float)) and not isinstance(v, bool):
        return round(float(v), 2)
    if isinstance(v, str):
        return re.sub(r"\s+", " ", v.strip().lower().replace("’", "'"))
    return v


def _norm_action(a: dict) -> str:
    return json.dumps({k: _norm_value(v) for k, v in sorted(a.items())}, sort_keys=True)


def score(pred: dict | None, gold: dict) -> dict:
    """exact: same set of actions (case-insensitive strings, numbers compared as numbers).
    types: same action types. fields: share of gold fields reproduced exactly."""
    if pred is None:
        return {"valid": False, "exact": False, "types": False, "fields": 0.0}
    p_actions = [a for a in pred.get("actions", []) if isinstance(a, dict)]
    g_actions = gold["actions"]
    exact = sorted(map(_norm_action, p_actions)) == sorted(map(_norm_action, g_actions))
    types = sorted(a.get("type", "") for a in p_actions) == sorted(a["type"] for a in g_actions)
    total = hit = 0
    for i, g in enumerate(g_actions):
        p = p_actions[i] if i < len(p_actions) else {}
        for k, v in g.items():
            total += 1
            hit += _norm_value(p.get(k)) == _norm_value(v)
    return {"valid": True, "exact": exact, "types": types, "fields": hit / max(1, total)}
