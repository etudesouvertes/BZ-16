# 弓の試聴: out\harmonic\wide\w の音を、止めるまで順に鳴らし続ける。
# 同じ弾き方 (弓圧・弓速) で 平板 → 倍音をそろえた形 3 つ の順に鳴らし、次の弾き方に移る。1 つ約 9 秒 (C3・C4・C5)。
#   play_bow.ps1            代表の 4 つの弾き方 (16 個、一周 約 2 分半)
#   play_bow.ps1 -All       全部の弾き方 (64 個、一周 約 10 分)
#   play_bow.ps1 -List      鳴らさずに順番だけ表示
# キー: Q か Ctrl+C = 止める、N = 次へ、B = 前へ、R = 今の音を繰り返す (もう一度で解除)
param([switch]$All, [switch]$List, [string]$Dir = (Join-Path $PSScriptRoot '..\out\harmonic\wide\w'))
$ErrorActionPreference = 'Stop'

$shapes = [ordered]@{ '0_flat' = '平板 (今の弓の音)'; 'h4_opt1' = '倍音をそろえた形 (2-4 倍)'
                      'h6_opt2' = '倍音をそろえた形 (2-6 倍)'; 'h8_opt2' = '倍音をそろえた形 (2-8 倍)' }
if ($All) { $plays = foreach ($p in '1.0', '1.4', '2.0', '3.0') { foreach ($s in '1.0', '0.7', '0.55', '0.5') { , @($p, $s) } } }
else { $plays = @(@('1.0', '1.0'), @('1.4', '0.7'), @('1.4', '0.55'), @('3.0', '0.5')) }

$items = @(foreach ($pl in $plays) {
    foreach ($k in $shapes.Keys) {
        $f = Join-Path $Dir ('{0}_p{1}_s{2}.wav' -f $k, $pl[0], $pl[1])
        if (Test-Path -LiteralPath $f) { [pscustomobject]@{ File = (Resolve-Path -LiteralPath $f).Path; Shape = $shapes[$k]; P = $pl[0]; S = $pl[1] } }
        else { Write-Warning "見つかりません: $f" }
    }
})
if ($items.Count -eq 0) { Write-Host "音のファイルがありません: $Dir"; exit 1 }

function Show-Item([int]$n) {
    $x = $items[$n]
    '{0,2}/{1}  Pressure {2}  Speed {3,-4}  {4}   [{5}]' -f ($n + 1), $items.Count, $x.P, $x.S, $x.Shape, (Split-Path $x.File -Leaf)
}
if ($List) { for ($n = 0; $n -lt $items.Count; $n++) { Show-Item $n }; exit 0 }

$canKey = -not [Console]::IsInputRedirected
Write-Host 'Q = 止める   N = 次へ   B = 前へ   R = 繰り返し'
$player = New-Object System.Media.SoundPlayer
$i = 0; $repeat = $false; $quit = $false
try {
    while (-not $quit) {
        Write-Host (Show-Item $i)
        $bytes = [IO.File]::ReadAllBytes($items[$i].File)
        $sec = ($bytes.Length - 44) / [BitConverter]::ToInt32($bytes, 28)   # 大きさ ÷ 1 秒のバイト数
        $player.SoundLocation = $items[$i].File
        $player.Play()
        $clock = [Diagnostics.Stopwatch]::StartNew()
        $step = 1
        while ($clock.Elapsed.TotalSeconds -lt $sec + 0.4) {
            Start-Sleep -Milliseconds 50
            if (-not ($canKey -and [Console]::KeyAvailable)) { continue }
            $key = [Console]::ReadKey($true).Key
            if ($key -eq 'Q') { $quit = $true; break }
            if ($key -eq 'N') { $repeat = $false; break }
            if ($key -eq 'B') { $repeat = $false; $step = -1; break }
            if ($key -eq 'R') { $repeat = -not $repeat; Write-Host $(if ($repeat) { '      繰り返し: 入' } else { '      繰り返し: 切' }) }
        }
        if (-not $repeat) { $i = ($i + $step + $items.Count) % $items.Count }
    }
}
finally { $player.Stop(); $player.Dispose() }
