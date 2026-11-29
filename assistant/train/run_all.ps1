# One-shot training on Windows with an NVIDIA GPU. Run from this folder in PowerShell:
#   powershell -ExecutionPolicy Bypass -File run_all.ps1
# Re-running is safe; finished steps are skipped where possible.
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

if (-not (Test-Path .venv)) {
  Write-Host "== Creating Python environment"
  py -3.11 -m venv .venv 2>$null; if ($LASTEXITCODE -ne 0) { python -m venv .venv }
}
$py = ".\.venv\Scripts\python.exe"

Write-Host "== Installing PyTorch with CUDA (about 2.5 GB the first time)"
& $py -m pip install --upgrade pip
& $py -m pip install torch --index-url https://download.pytorch.org/whl/cu124
# A CPU-only torch (e.g. pulled in by another requirements file) blocks the GPU: replace it.
& $py -c "import torch, sys; sys.exit(0 if torch.version.cuda else 1)"
if ($LASTEXITCODE -ne 0) {
  Write-Host "== Replacing CPU-only PyTorch with the CUDA build"
  & $py -m pip install --force-reinstall --no-deps torch --index-url https://download.pytorch.org/whl/cu124
}
& $py -m pip install -r requirements.txt
& $py -c "import torch; assert torch.cuda.is_available(), 'PyTorch cannot see your GPU - update the NVIDIA driver'; print('GPU:', torch.cuda.get_device_name(0))"
if ($LASTEXITCODE -ne 0) { throw "PyTorch cannot use the GPU - stopping." }

Write-Host "== Making training data"
& $py ..\data\generate.py --out ..\data

Write-Host "== Training (about 15-30 minutes)"
& $py train.py @args
if ($LASTEXITCODE -ne 0 -or -not (Test-Path out\merged)) { throw "Training failed (exit $LASTEXITCODE) - see the messages above." }

Write-Host "== Scoring"
& $py eval.py --show 15

Write-Host "== Converting to GGUF for the free server"
if (-not (Test-Path llama.cpp)) { git clone --depth 1 https://github.com/ggml-org/llama.cpp }
# Not llama.cpp's requirements file: it pins a CPU-only torch and an older transformers,
# which would break the GPU for the next run. The converter only needs these on top.
& $py -m pip install sentencepiece "protobuf>=4.21,<5" .\llama.cpp\gguf-py
& $py llama.cpp\convert_hf_to_gguf.py out\merged --outtype q8_0 --outfile model.gguf
if ($LASTEXITCODE -ne 0 -or -not (Test-Path model.gguf)) { throw "GGUF conversion failed - see the messages above." }

Write-Host ""
Write-Host "Done. Upload assistant\train\model.gguf to your Hugging Face Space (see README step 3)."
