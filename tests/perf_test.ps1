# Obciazenie i zmiana formatu: ISO Recorder nagrywa 1080p50 i 720p25 (growing), a program rownoczesnie gra 1080p50
# przy koncu pliku w odtwarzaczu i markery w playliscie, z oboma wyjsciami NDI. Na koniec odtwarzacz przechodzi na
# plik 720p25 przy trwajacym odbiorze NDI.
# Uzycie:  tests\perf_test.ps1 [-Exe ..] [-Recorder ..]
param([string]$Exe = '', [string]$Recorder = 'D:\opencode\iso recorder\build\IsoRecorder.exe')
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\session.ps1"
if (-not $Exe) { $Exe = "$root\build\IsoGrowingPlayer.exe" }
$dir = New-TestDir
$work = New-TestDir
# lista kanalow ISO Recordera: zapis domyslnej, zmiana formatu
$saved = $env:PATH; $env:PATH = "$qtBin;$gstBin;$saved"; $env:ISOREC_PROFILE = 'isogptest'
$p = Start-Process $Recorder -ArgumentList @('--demo', 2, '--lang', 'en', '--out', "`"$dir`"", '--container', 'mp4', '--growing', '--save-list', "`"$work\list.json`"") -PassThru
if (-not $p.WaitForExit(40000)) { $p.Kill() }
$list = Get-Content "$work\list.json" -Raw -Encoding utf8 | ConvertFrom-Json
$list.channels[0].input.width = 1920; $list.channels[0].input.height = 1080; $list.channels[0].input.fps = 50
$list.channels[0].input.pattern = 100; $list.channels[0].output.video.bitrateKbps = 20000
$list.channels[1].input.pattern = 100
[IO.File]::WriteAllText("$work\list.json", ($list | ConvertTo-Json -Depth 8))
$rec = Start-Process $Recorder -ArgumentList @('--list', "`"$work\list.json`"", '--lang', 'en', '--rec-delay', 3, '--rec-test', 60, '--dump-log', "`"$work\rec.log`"") -PassThru
$env:PATH = $saved; $env:ISOREC_PROFILE = $null

$c = @('buffer 2', 'until 30 FILE _TEST_1_', 'wait 6', 'open _TEST_1_ live', 'until 15 PLAYER state=playing', 'wait 2',
    'last 5', 'last 3', 'last 2', 'pl loop 1', 'pl cue 1 play', 'wait 1', 'report a', 'echo LOAD', 'wait 15', 'report b',
    'speed 50', 'jump -10', 'wait 0.3', 'report c', 'wait 5', 'report d', 'speed 100', 'live', 'wait 2',
    'report pre', 'echo SWITCH', 'wait 8', 'report mid', 'open _TEST_2_ live', 'wait 8', 'report e')
$s = Start-Session $Exe $dir $c $work @('--ndi')
$sw = [Diagnostics.Stopwatch]::StartNew(); $cpu = @(); $recv = @{}
function Wait-Echo([string]$word) { while ($sw.Elapsed.TotalSeconds -lt 90 -and -not $s.Process.HasExited) { if ((Get-Content $s.Out -ErrorAction SilentlyContinue) -contains $word) { return $true }; Start-Sleep -Milliseconds 100 }; $false }
function Start-Receiver([string]$name, [string]$tag) {
    $log = Join-Path $work "$tag.log"
    $env:GST_DEBUG = 'ndireceiver:5,ndisrc:6'; $env:GST_DEBUG_NO_COLOR = '1'
    $p = Start-Process "$gstBin\gst-launch-1.0.exe" -ArgumentList "-v ndisrc ndi-name=`"$name`" timeout=15000 ! ndisrcdemux name=d d.video ! queue ! fakesink sync=false d.audio ! queue ! fakesink sync=false" `
        -PassThru -WindowStyle Hidden -RedirectStandardError $log -RedirectStandardOutput "$log.out"
    $env:GST_DEBUG = $null; $env:GST_DEBUG_NO_COLOR = $null
    [pscustomobject]@{ Process = $p; Log = $log }
}
function Rate($r) {
    $t = @(Get-Content $r.Log | Where-Object { $_ -match 'Received video frame' } | ForEach-Object { if ($_ -match '^(\d+):(\d+):(\d+)\.(\d+)') { [int]$Matches[1] * 3600 + [int]$Matches[2] * 60 + [int]$Matches[3] + [double]("0." + $Matches[4]) } })
    if ($t.Count -lt 80) { return @(0, 999, $t.Count) }
    $gaps = for ($i = 51; $i -lt $t.Count; $i++) { $t[$i] - $t[$i - 1] }
    @((($t.Count - 51) / ($t[-1] - $t[50])), (($gaps | Measure-Object -Maximum).Maximum * 1000), $t.Count)
}
if (Wait-Echo 'LOAD') {
    $m = Start-Receiver "$env:COMPUTERNAME (ISO GrowingPlayer)" 'main'
    Start-Sleep 5
    $s.Process.Refresh(); $t0 = $s.Process.TotalProcessorTime.TotalSeconds; $w0 = $sw.Elapsed.TotalSeconds
    Start-Sleep 8
    $s.Process.Refresh(); $load = ($s.Process.TotalProcessorTime.TotalSeconds - $t0) / ($sw.Elapsed.TotalSeconds - $w0)
    $ram = [int]($s.Process.WorkingSet64 / 1MB)
    $m.Process.Kill(); $null = $m.Process.WaitForExit(5000)
    $loadReceiver = $m
    "info  procesor programu: {0:N1} rdzenia z {1}, pamiec {2} MB" -f $load, $env:NUMBER_OF_PROCESSORS, $ram
}
if (Wait-Echo 'SWITCH') {
    $m = Start-Receiver "$env:COMPUTERNAME (ISO GrowingPlayer)" 'switch'
    Start-Sleep 14
    $m.Process.Kill(); $null = $m.Process.WaitForExit(5000)
    $kinds = @(Select-String -Path $m.Log -Pattern 'xres: (\d+), yres: (\d+), FourCC: \d+, frame_rate_N: (\d+)' | ForEach-Object { "$($_.Matches[0].Groups[1].Value)x$($_.Matches[0].Groups[2].Value)@$($_.Matches[0].Groups[3].Value)" })
    $after = @($kinds | Where-Object { $_ -eq '1280x720@25' }).Count
    Check 'zmiana formatu pliku przy wlaczonym NDI: ten sam odbiornik dostaje nowy format i dalej klatki' (($kinds -contains '1920x1080@50') -and $after -ge 75) "(1080p50: $(@($kinds | Where-Object { $_ -eq '1920x1080@50' }).Count) klatek, potem 720p25: $after)"
}
$s = Complete-Session $s
# analiza dziennika odbiornika po zakonczeniu etapow - trwa kilka sekund
$x = if ($loadReceiver) { Rate $loadReceiver } else { @(0, 0, 0) }
Check 'NDI 1080p50 przy nagrywaniu i dwoch odtwarzaczach: ok. 50 kl./s' ($x[0] -gt 48 -and $x[0] -lt 51.5) ("({0:N2} kl./s, najdluzsza przerwa {1:N0} ms, {2} klatek)" -f $x[0], $x[1], $x[2])
$r = $s.Reports
$adv = (Num $r.b.PLAYER.pos) - (Num $r.a.PLAYER.pos)
Check 'odtwarzacz trzyma czas rzeczywisty (1080p50, przy koncu pliku)' ($adv -gt 14.0 -and $adv -lt 16.5) ("({0:N2} s materialu w ok. 15 s)" -f $adv)
$adv = (Num $r.d.PLAYER.pos) - (Num $r.c.PLAYER.pos)
Check '50% na 1080p50' (Near $adv 2.5 0.3) ("({0:N2} s w 5 s)" -f $adv)
Check 'format wyjscia idzie za plikiem' ($r.b.PLAYER.outfmt -eq '1920x1080@50.00' -and $r.e.PLAYER.outfmt -eq '1280x720@25.00') "($($r.b.PLAYER.outfmt) -> $($r.e.PLAYER.outfmt))"
Check 'po zmianie pliku dalej gra' ($r.e.PLAYER.state -in 'playing', 'waiting' -and $r.e.PLAYER.file -match '_TEST_2_')
Stop-Recorder $rec 60
Remove-TestProfile
if ($env:ISOGP_KEEP) { "pliki: $dir  $work" } else { Remove-Item $dir, $work -Recurse -Force -ErrorAction SilentlyContinue }
"Wynik: bledow $errors"
exit $errors
