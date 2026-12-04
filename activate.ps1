# Activate ESP-IDF for this project (Windows PowerShell).
# Usage (from the project root):  . .\activate.ps1
#
# How ESP-IDF is located, in order:
#   1. $env:IDF_PATH, if already set
#   2. The ESP-IDF Installation Manager (EIM) registry: eim_idf.json
# Then the official $IDF_PATH\export.ps1 sets up PATH for all installed targets.

$RequiredIdf = "v6.1"

if (Get-Command conda -ErrorAction SilentlyContinue) { conda deactivate 2>$null }

if (-not $env:IDF_PATH) {
    $eimJsonCandidates = @(
        "C:\Espressif\tools\eim_idf.json",
        "$env:USERPROFILE\.espressif\tools\eim_idf.json"
    )
    foreach ($json in $eimJsonCandidates) {
        if (-not (Test-Path $json)) { continue }
        $eim = Get-Content $json -Raw | ConvertFrom-Json
        $idf = $eim.idfInstalled | Where-Object { $_.name -like "$RequiredIdf*" } | Select-Object -First 1
        if (-not $idf) { $idf = $eim.idfInstalled | Select-Object -First 1 }
        if ($idf -and (Test-Path $idf.activationScript)) {
            . $idf.activationScript *> $null
            break
        }
    }
}

if (-not $env:IDF_PATH -or -not (Test-Path "$env:IDF_PATH\export.ps1")) {
    Write-Host "ESP-IDF not found. Install ESP-IDF $RequiredIdf (see README.md), or set `$env:IDF_PATH first." -ForegroundColor Red
    return
}

. "$env:IDF_PATH\export.ps1" *> $null

if (-not (Get-Command xtensa-esp32s3-elf-gcc -ErrorAction SilentlyContinue)) {
    Write-Host "ESP32-S3 toolchain missing. Run:  & `"`$env:IDF_PATH\install.ps1`" esp32s3" -ForegroundColor Red
    return
}

$ver = (idf.py --version) 2>$null
if ($ver -notmatch [regex]::Escape($RequiredIdf)) {
    Write-Host "Warning: project expects ESP-IDF $RequiredIdf, found: $ver" -ForegroundColor Yellow
}
Write-Host "Ready: $ver (ESP32-S3)" -ForegroundColor Green
