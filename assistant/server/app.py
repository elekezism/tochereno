"""TOCHE assistant API - runs the fine-tuned GGUF model on CPU (free Hugging Face Space).

POST /parse  {"message": "spent $250 on materials at lowes for belinda's gate"}
  -> {"actions": [...], "ms": 412}
GET  /       -> {"ok": true, "model": "..."}

Model file: MODEL_PATH (default ./model.gguf). If it is missing and MODEL_REPO is set,
it is downloaded from that Hugging Face model repo (MODEL_FILE, default model.gguf).
"""
from __future__ import annotations

import json
import os
import threading
import time
from pathlib import Path

from contextlib import asynccontextmanager

from fastapi import FastAPI, HTTPException
from fastapi.middleware.cors import CORSMiddleware
from pydantic import BaseModel, Field

# Must match assistant/train/common.py exactly - the model was trained with it.
SYSTEM_PROMPT = "You turn a contractor's chat message into TOCHE Ops actions. Reply with JSON only."
MAX_MESSAGE = 600

@asynccontextmanager
async def lifespan(_app):
    try:  # load the model at boot so the first message is fast
        get_llm()
    except Exception as e:  # keep serving /, which reports ok: false
        print("model failed to load:", e)
    yield


app = FastAPI(title="TOCHE assistant", lifespan=lifespan)
app.add_middleware(
    CORSMiddleware,
    allow_origins=[o.strip() for o in os.environ.get("ALLOWED_ORIGINS", "*").split(",")],
    allow_methods=["GET", "POST"],
    allow_headers=["content-type"],
)

_llm = None
_lock = threading.Lock()  # llama.cpp handles one request at a time
_model_name = ""


def parse_output(text: str) -> dict | None:
    start = text.find("{")
    if start < 0:
        return None
    depth = 0
    for i, ch in enumerate(text[start:], start):
        depth += ch == "{"
        depth -= ch == "}"
        if depth == 0:
            try:
                obj = json.loads(text[start : i + 1])
            except json.JSONDecodeError:
                return None
            return obj if isinstance(obj, dict) and isinstance(obj.get("actions"), list) else None
    return None


def get_llm():
    global _llm, _model_name
    if _llm is not None:
        return _llm
    if os.environ.get("MOCK_MODEL"):  # used by tests; no real model
        from mock_model import MockLlama
        _llm, _model_name = MockLlama(), "mock"
        return _llm
    path = Path(os.environ.get("MODEL_PATH", Path(__file__).parent / "model.gguf"))
    if not path.exists():
        repo = os.environ.get("MODEL_REPO")
        if not repo:
            raise RuntimeError(f"No model at {path} and MODEL_REPO is not set")
        from huggingface_hub import hf_hub_download
        path = Path(hf_hub_download(repo, os.environ.get("MODEL_FILE", "model.gguf")))
    from llama_cpp import Llama
    _llm = Llama(model_path=str(path), n_ctx=512, n_threads=os.cpu_count() or 2, verbose=False)
    _model_name = path.name
    return _llm


class ParseIn(BaseModel):
    message: str = Field(min_length=1, max_length=MAX_MESSAGE)


@app.get("/")
def health():
    return {"ok": _llm is not None, "model": _model_name}


@app.post("/parse")
def parse(body: ParseIn):
    try:
        llm = get_llm()
    except Exception as e:
        raise HTTPException(503, f"model not loaded: {e}")
    t0 = time.time()
    with _lock:
        out = llm.create_chat_completion(
            messages=[{"role": "system", "content": SYSTEM_PROMPT}, {"role": "user", "content": body.message.strip()}],
            temperature=0,
            max_tokens=256,
            response_format={"type": "json_object"},  # grammar-constrained: always valid JSON
        )
    text = out["choices"][0]["message"]["content"] or ""
    parsed = parse_output(text) or {"actions": [{"type": "unknown"}]}
    actions = [a for a in parsed["actions"] if isinstance(a, dict) and isinstance(a.get("type"), str)][:8]
    return {"actions": actions or [{"type": "unknown"}], "ms": round((time.time() - t0) * 1000)}
