# ビルドした BZ-16.vst3 を C:\Program Files\Common Files\VST3 に写す。
# 管理者の PowerShell で実行する。DAW は先に閉じておく (開いていると上書きできない)。
# 使い方: powershell -ExecutionPolicy Bypass -File scripts\install_vst3.ps1
$ErrorActionPreference = 'Stop'
$src = Join-Path $PSScriptRoot '..\build\BZ16_artefacts\Release\VST3\BZ-16.vst3'
$dst = 'C:\Program Files\Common Files\VST3'

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { Write-Error '管理者として開いた PowerShell で実行してください。' }
if (-not (Test-Path $src)) { Write-Error "ビルドした VST3 がありません: $src" }

$src = (Resolve-Path $src).Path
Copy-Item -Recurse -Force $src $dst
Write-Host "copied: $src -> $dst"
