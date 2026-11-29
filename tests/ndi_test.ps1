# Wyjscia NDI odbierane na tym samym komputerze (gst-launch: ndisrc):
#   - oba zrodla sa widoczne i niezalezne: obraz kazdego zgadza sie (PSNR) z klatka z pliku, na ktorej stoi jego player;
#   - dzwiek przy 100% i cisza przy innej predkosci;
#   - ciaglosc klatek podczas ciec miedzy markerami playlisty.
# Uzycie:  tests\ndi_test.ps1 [-Exe ..] [-Recorder ..]      (wymaga NDI Runtime i ffmpeg w PATH)
param([string]$Exe = '', [string]$Recorder = 'D:\opencode\iso recorder\build\IsoRecorder.exe')
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\session.ps1"
if (-not $Exe) { $Exe = "$root\build\IsoGrowingPlayer.exe" }
$dir = New-TestDir
$work = New-TestDir
$rec = Start-Recorder $Recorder $dir @('--container', 'mp4', '--rec-delay', 3, '--rec-test', 20, '--pattern', 100) 1
Stop-Recorder $rec 60
$file = (Get-ChildItem $dir -Filter *.mp4 | Select-Object -First 1)
$host_ = $env:COMPUTERNAME
$main = "$host_ (ISO GrowingPlayer)"
$list = "$host_ (ISO GrowingPlayer Playlist)"

# Odbior: zapisuje klatki (co ktoras) jako PNG i liczy ramki w dzienniku odbiornika NDI.
function Receive-Ndi([string]$name, [int]$seconds, [string]$tag) {
    $log = Join-Path $work "$tag.log"
    $audio = Join-Path $work "$tag.pcm"
    $png = Join-Path $work "$tag.png"
    $a = "ndisrc ndi-name=`"$name`" timeout=15000 connect-timeout=15000 ! ndisrcdemux name=d " +
        "d.video ! queue ! tee name=t ! queue ! fakesink sync=false " +
        "t. ! queue leaky=downstream max-size-buffers=1 ! videoconvert ! pngenc ! multifilesink location=`"$($png -replace '\\','/')`" " +
        "d.audio ! queue ! audioconvert ! audio/x-raw,format=S16LE ! filesink location=`"$($audio -replace '\\','/')`""
    $env:GST_DEBUG = 'ndireceiver:5'; $env:GST_DEBUG_NO_COLOR = '1'
    $p = Start-Process "$gstBin\gst-launch-1.0.exe" -ArgumentList $a -PassThru -WindowStyle Hidden -RedirectStandardError $log -RedirectStandardOutput "$log.out"
    $env:GST_DEBUG = $null; $env:GST_DEBUG_NO_COLOR = $null
    [pscustomobject]@{ Process = $p; Log = $log; Audio = $audio; Png = $png; Seconds = $seconds; Clock = [Diagnostics.Stopwatch]::StartNew() }
}
function Complete-Ndi($r) {
    # czas liczony od startu odbiornika - dwa odbiorniki pracuja rownoczesnie, w tym samym etapie skryptu
    $left = [int][Math]::Max(0, $r.Seconds * 1000 - $r.Clock.ElapsedMilliseconds)
    if (-not $r.Process.WaitForExit($left)) { $r.Process.Kill(); $null = $r.Process.WaitForExit(5000) }
    $video = @(Select-String -Path $r.Log -Pattern 'Received video frame').Count
    $audioFrames = @(Select-String -Path $r.Log -Pattern 'Received audio frame').Count
    $peak = 0
    if (Test-Path $r.Audio) {
        $b = [IO.File]::ReadAllBytes($r.Audio)
        $from = [Math]::Max(0, $b.Length - 96000)
        for ($i = $from - ($from % 2); $i -lt $b.Length - 1; $i += 2) { $v = [Math]::Abs([int][BitConverter]::ToInt16($b, $i)); if ($v -gt $peak) { $peak = $v } }
    }
    $r | Add-Member -NotePropertyName Video -NotePropertyValue $video -Force
    $r | Add-Member -NotePropertyName AudioFrames -NotePropertyValue $audioFrames -Force
    $r | Add-Member -NotePropertyName Peak -NotePropertyValue $peak -PassThru -Force
}
# PSNR obrazu z NDI wzgledem klatki n z pliku
function Psnr([string]$png, [int]$n) {
    $o = cmd /c "ffmpeg -hide_banner -i `"$png`" -i `"$($file.FullName)`" -lavfi `"[1:v]select=eq(n\,$n),scale=in_color_matrix=bt709:in_range=tv,format=rgb24[r];[0:v]format=rgb24[a];[a][r]psnr`" -frames:v 1 -f null - 2>&1"
    $m = [regex]::Match(($o -join ' '), 'average:(inf|[\d.]+)')
    if (-not $m.Success) { return 0 }
    if ($m.Groups[1].Value -eq 'inf') { return 99 }
    [double]::Parse($m.Groups[1].Value, $inv)
}
function Wait-Echo($s, [string]$word, [int]$limit = 60) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($sw.Elapsed.TotalSeconds -lt $limit -and -not $s.Process.HasExited) {
        if ((Get-Content $s.Out -ErrorAction SilentlyContinue) -contains $word) { return $true }
        Start-Sleep -Milliseconds 100
    }
    $false
}

$mk = { param($a, $b) @("seek $a", 'wait 0.2', 'a', "seek $b", 'wait 0.2', 'b', 'addab') }
$c = @('wait 2', "open $($file.Name)", 'until 15 PLAYER state=paused', 'wait 0.3') + (& $mk 2 3.96) + (& $mk 10 11.96) + (& $mk 5 6.96) + @(
    # 1: oba wyjscia stoja na roznych klatkach
    'seek 3', 'pl cue 2', 'wait 1', 'report still', 'echo STILL', 'wait 11',
    # 2: 100% - dzwiek
    'seek 1', 'speed 100', 'play', 'pl loop 1', 'pl cue 1 play', 'echo PLAY', 'wait 12', 'report playing',
    # 3: 50% - cisza
    'seek 1', 'speed 50', 'play', 'echo SLOW', 'wait 11', 'report slow')
$s = Start-Session $Exe $dir $c $work @('--ndi')
if (Wait-Echo $s 'STILL') {
    $a = Receive-Ndi $main 8 'still_main'; $b = Receive-Ndi $list 8 'still_list'
    $a = Complete-Ndi $a; $b = Complete-Ndi $b
    $right = Psnr $a.Png 75; $other = Psnr $a.Png 250
    Check "NDI '$main': obraz jak klatka 75 z pliku" ($a.Video -ge 25 -and $right -gt 35 -and $right -gt $other + 3) ("({0} klatek, PSNR {1:N1} dB; inna klatka {2:N1} dB)" -f $a.Video, $right, $other)
    $right = Psnr $b.Png 250; $other = Psnr $b.Png 75
    Check "NDI '$list': obraz jak klatka 250 (punkt wejscia markera 2)" ($b.Video -ge 25 -and $right -gt 35 -and $right -gt $other + 3) ("({0} klatek, PSNR {1:N1} dB; inna klatka {2:N1} dB)" -f $b.Video, $right, $other)
    Check 'pauza: dzwiek to cisza, ramki plyna dalej' ($a.AudioFrames -ge 25 -and $a.Peak -lt 40 -and $b.Peak -lt 40) "(szczyt $($a.Peak), $($b.Peak))"
} else { Check 'program doszedl do etapu 1' $false }
if (Wait-Echo $s 'PLAY') {
    $a = Receive-Ndi $main 10 'play_main'; $b = Receive-Ndi $list 10 'play_list'
    $a = Complete-Ndi $a; $b = Complete-Ndi $b
    Check '100%: dzwiek na obu wyjsciach' ($a.Peak -gt 500 -and $b.Peak -gt 500) "(szczyt $($a.Peak), $($b.Peak))"
    # ciaglosc: znaczniki czasu kolejnych klatek playlisty (petla 3 markerow po 2 s = ciecie co 2 s)
    $stamps = @(Select-String -Path $b.Log -Pattern 'Received video frame.*?timecode:? ?(\d+)' | ForEach-Object { [long]$_.Matches[0].Groups[1].Value })
    $first = Get-Content $b.Log | Where-Object { $_ -match 'Received video frame' }
    $times = @($first | ForEach-Object { if ($_ -match '^(\d+):(\d+):(\d+)\.(\d+)') { [int]$Matches[1] * 3600 + [int]$Matches[2] * 60 + [int]$Matches[3] + [double]("0." + $Matches[4]) } })
    $gaps = for ($i = 26; $i -lt $times.Count; $i++) { $times[$i] - $times[$i - 1] }
    $span = if ($times.Count -gt 27) { $times[-1] - $times[25] } else { 0 }
    $rate = if ($span -gt 0) { ($times.Count - 26) / $span } else { 0 }
    $worst = ($gaps | Measure-Object -Maximum).Maximum
    $big = @($gaps | Where-Object { $_ -gt 0.065 }).Count
    Check 'playlista przez ciecia: stale ok. 25 kl./s bez dziur' ($rate -gt 24.5 -and $rate -lt 25.5 -and $worst -lt 0.2) ("({0} klatek, {1:N2} kl./s, najdluzsza przerwa {2:N0} ms, przerw > 65 ms: {3})" -f $times.Count, $rate, ($worst * 1000), $big)
} else { Check 'program doszedl do etapu 2' $false }
if (Wait-Echo $s 'SLOW') {
    $a = Complete-Ndi (Receive-Ndi $main 8 'slow_main')
    Check '50%: cisza (dzwiek tylko przy 100%)' ($a.Video -ge 25 -and $a.Peak -lt 40) "($($a.Video) klatek, szczyt $($a.Peak))"
} else { Check 'program doszedl do etapu 3' $false }
$s = Complete-Session $s
$r = $s.Reports
Check 'raport programu: oba wyjscia NDI aktywne' ($r.still.PLAYER.ndi -eq '1' -and $r.still.PL.ndi -eq '1') "($($r.still.PLAYER.outfmt))"
Remove-TestProfile
if ($env:ISOGP_KEEP) { "pliki: $dir  $work" } else { Remove-Item $dir, $work -Recurse -Force -ErrorAction SilentlyContinue }
"Wynik: bledow $errors"
exit $errors
