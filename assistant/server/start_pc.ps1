# Runs the assistant on this PC and makes it reachable at https://assistant.tochereno.com.
# One-time setup:  powershell -ExecutionPolicy Bypass -File start_pc.ps1 -Install
#   (creates .venv, and adds a shortcut so it starts by itself when you sign in to Windows)
# Run now:         powershell -ExecutionPolicy Bypass -File start_pc.ps1
# Needs: ..\train\model.gguf, cloudflared.exe in this folder, and ~\.cloudflared\config.yml
param([switch]$Install)
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
$py = ".\.venv\Scripts\python.exe"

if ($Install) {
    if (-not (Test-Path $py)) { py -3.11 -m venv .venv }
    & $py -m pip install -q --upgrade pip
    & $py -m pip install -q "fastapi>=0.110" "uvicorn[standard]>=0.29" "huggingface_hub>=0.23"
    # 0.3.2: newer prebuilt Windows wheels use CPU instructions older CPUs (e.g. i7-7700K) lack.
    & $py -m pip install -q --only-binary :all: "llama-cpp-python==0.3.2" `
        --extra-index-url https://abetlen.github.io/llama-cpp-python/whl/cpu
    $startup = [Environment]::GetFolderPath("Startup")
    $cmd = "powershell -WindowStyle Hidden -ExecutionPolicy Bypass -File `"$PSCommandPath`""
    Set-Content -Path (Join-Path $startup "TOCHE assistant.cmd") -Value "@start `"`" $cmd" -Encoding ascii
    Write-Host "Installed. It will start by itself when you sign in to Windows."
}

$env:MODEL_PATH = (Resolve-Path ..\train\model.gguf).Path
$env:ALLOWED_ORIGINS = "https://tochereno.com,https://www.tochereno.com,http://localhost:5173"
Get-Process cloudflared, uvicorn -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Process -WindowStyle Hidden -FilePath .\.venv\Scripts\uvicorn.exe `
    -ArgumentList "app:app --host 127.0.0.1 --port 7860" `
    -RedirectStandardOutput server.log -RedirectStandardError server.err.log
Start-Process -WindowStyle Hidden -FilePath .\cloudflared.exe -ArgumentList "tunnel run toche-assistant" `
    -RedirectStandardOutput tunnel.log -RedirectStandardError tunnel.err.log
Write-Host "Assistant running: https://assistant.tochereno.com (logs: server*.log, tunnel*.log)"
