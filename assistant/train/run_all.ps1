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
& $py -m pip install -r requirements.txt
& $py -c "import torch; assert torch.cuda.is_available(), 'PyTorch cannot see your GPU - update the NVIDIA driver'; print('GPU:', torch.cuda.get_device_name(0))"

Write-Host "== Making training data"
& $py ..\data\generate.py --out ..\data

Write-Host "== Training (about 15-30 minutes)"
& $py train.py @args

Write-Host "== Scoring"
& $py eval.py --show 15

Write-Host "== Converting to GGUF for the free server"
if (-not (Test-Path llama.cpp)) { git clone --depth 1 https://github.com/ggml-org/llama.cpp }
& $py -m pip install -r llama.cpp\requirements\requirements-convert_hf_to_gguf.txt
& $py llama.cpp\convert_hf_to_gguf.py out\merged --outtype q8_0 --outfile model.gguf

Write-Host ""
Write-Host "Done. Upload assistant\train\model.gguf to your Hugging Face Space (see README step 3)."
