# BZ-16 の検査（音源・埋め込んだ形・プラグイン本体・メモリの確保）を全部走らせる。1 つでも失敗したら、終了コード 1 で終わる。
# 使い方: powershell -ExecutionPolicy Bypass -File scripts\test.ps1 [-NoBuild] [-TimeScale <倍率>]
#   -TimeScale  実時間を測る検査の上限を何倍にするか（初めは 2、GitHub では 4）。音や動作の基準は変わらない
# 結果は build\test-logs に残る。pluginval は scripts\validate.ps1
param([switch]$NoBuild, [double]$TimeScale = $(if ($env:GITHUB_ACTIONS) { 4 } else { 2 }))
$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $root

$proc = "build\BZ16_ProcTest_artefacts\Release\BZ16_ProcTest.exe"
# 長くかかるものから始める
$suites = @(
    @{ Name = "Cache"; Exe = $proc; Arguments = "cache" }
    @{ Name = "Offline1"; Exe = $proc; Arguments = "offline1" }
    @{ Name = "Shapes"; Exe = "build\cpp\Release\shapetables.exe"; Arguments = "data presets\factory check" }
    @{ Name = "Offline2"; Exe = $proc; Arguments = "offline2" }
    @{ Name = "Engine"; Exe = "build\cpp\Release\regress.exe"; Arguments = "data" }
    @{ Name = "Realtime"; Exe = "build\BZ16_RealtimeTest_artefacts\Release\BZ16_RealtimeTest.exe"; Arguments = "" }
    @{ Name = "Midi"; Exe = $proc; Arguments = "midi" }
    @{ Name = "Destroy"; Exe = $proc; Arguments = "destroy"; Alone = $true }  # 止まるまでの実時間を測るので、ほかと同時に走らせない
)
if (-not $NoBuild) {
    $cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
    if (-not $cmake) {
        $cmake = Get-ChildItem "C:\Program Files\Microsoft Visual Studio\*\*\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" -ErrorAction SilentlyContinue |
            Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
    }
    if (-not $cmake) { throw "cmake.exe not found" }
    & $cmake --build build --config Release --target BZ16_ProcTest BZ16_RealtimeTest regress shapetables --parallel
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
foreach ($suite in $suites) { if (-not (Test-Path $suite.Exe)) { throw "$($suite.Exe) not found. Build it first." } }

$logDir = Join-Path $root "build\test-logs"
New-Item -ItemType Directory -Force $logDir | Out-Null
$env:BZ16_TEST_TIME_SCALE = $TimeScale.ToString([Globalization.CultureInfo]::InvariantCulture)
# 形の計算は 1 つで何コアも使うので、同時に走らせるのは 4 コアに 1 つまで
$atOnce = [Math]::Max(1, [Math]::Floor([Environment]::ProcessorCount / 4))
$limitMinutes = 15  # 1 つの検査の上限
$waiting = [Collections.Generic.List[object]]::new()
$suites | ForEach-Object { $waiting.Add($_) }
$running = [Collections.Generic.List[object]]::new()
$failed = @()

while ($waiting.Count -or $running.Count) {
    while ($waiting.Count -and $running.Count -lt $(if ($waiting[0].Alone) { 1 } else { $atOnce })) {
        $suite = $waiting[0]
        $waiting.RemoveAt(0)
        $log = Join-Path $logDir "$($suite.Name).txt"
        $start = @{ FilePath = (Join-Path $root $suite.Exe); WorkingDirectory = $root; NoNewWindow = $true; PassThru = $true
                    RedirectStandardOutput = $log; RedirectStandardError = (Join-Path $logDir "$($suite.Name).err.txt") }
        if ($suite.Arguments) { $start.ArgumentList = $suite.Arguments }
        $p = Start-Process @start
        $null = $p.Handle  # これがないと、終わったあとで ExitCode が読めない
        $running.Add([pscustomobject]@{ Name = $suite.Name; Process = $p; Log = $log; Watch = [Diagnostics.Stopwatch]::StartNew() })
    }
    Start-Sleep -Milliseconds 200
    foreach ($r in @($running)) {
        $inTime = $r.Watch.Elapsed.TotalMinutes -lt $limitMinutes
        if (-not $r.Process.HasExited) {
            if ($inTime) { continue }
            $r.Process.Kill()
        }
        $r.Process.WaitForExit()
        $null = $running.Remove($r)
        $lines = @([IO.File]::ReadAllLines($r.Log))
        $ok = @($lines | Where-Object { $_ -cmatch '^(OK|ok)\b' }).Count
        $ng = @($lines | Where-Object { $_ -cmatch '^(NG|FAIL)\b' })
        # 1 つも結果が出ていないのも失敗にする（何も確かめずに通らないように）
        $good = $inTime -and $r.Process.ExitCode -eq 0 -and $ok -gt 0 -and $ng.Count -eq 0
        $note = if (-not $inTime) { "stopped after $limitMinutes minutes" } else { "exit $($r.Process.ExitCode)" }
        Write-Host ("{0}  {1,-9} OK {2,4}  NG {3,3}  {4}, {5:0} s" -f $(if ($good) { "passed" } else { "FAILED" }), $r.Name, $ok, $ng.Count, $note, $r.Watch.Elapsed.TotalSeconds)
        if (-not $good) {
            $failed += $r.Name
            $shown = if ($ng.Count) { $ng } else { $lines | Select-Object -Last 15 }
            $shown | ForEach-Object { Write-Host "    $_" }
            # GitHub では、落ちた検査を実行結果のページにも出す（ログインしなくても読める）
            if ($env:GITHUB_ACTIONS) { Write-Host "::error title=$($r.Name) test failed ($note)::$(($shown -join '%0A'))" }
        }
    }
}
if ($failed) { Write-Host "FAILED: $($failed -join ', ')"; exit 1 }
Write-Host "All tests passed"
exit 0
