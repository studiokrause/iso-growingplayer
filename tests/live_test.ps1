# Program z oknem na plikach, ktore naprawde rosna (ISO Recorder, 2 kanaly, pauza nagrywania w trakcie):
# lista (czas startu, rosnaca dlugosc, opis bufora), odtwarzanie przy koncu, czekanie na bufor, pauza i wznowienie
# nagrania, zakonczenie nagrania, markery z konca, playlista grana podczas dalszego nagrywania.
# Uzycie:  tests\live_test.ps1 [-Exe ..] [-Recorder ..] [-Container mp4|mkv|ts|mov] [-Shots folder]
param([string]$Exe = '', [string]$Recorder = 'D:\opencode\iso recorder\build\IsoRecorder.exe', [string]$Container = 'mp4',
      [string]$Shots = '')
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\session.ps1"
if (-not $Exe) { $Exe = "$root\build\IsoGrowingPlayer.exe" }
$dir = New-TestDir
$work = New-TestDir
$shot = { param($n) if ($Shots) { "shot $($Shots -replace '\\','/')/$n.png" } else { '# bez zrzutu' } }
$commands = @(
    'buffer 4', 'report start',
    'until 25 FILE Waiting for buffer', 'report early1', 'wait 2.5', 'report early2',
    'open TEST_1 live', 'wait 0.2', 'report opening', (& $shot 'live_1_buffer'),
    'until 15 PLAYER state=playing', 'report started', 'wait 4', 'report playing',
    'last 3', 'report mark', 'from live', 'last 2', 'report marklive', 'pl cue 2 play', 'wait 2.4', 'report plnow', 'from playhead',
    'pl cue 1 play', 'wait 1', 'report plplay',
    # pauza nagrywania: odtwarzacz dochodzi do konca i czeka na bufor
    'until 30 FILE No new data', 'wait 1.2', 'until 15 PLAYER state=waiting', 'report waiting', (& $shot 'live_2_waiting'),
    'until 20 PLAYER flowing=1', 'until 20 PLAYER state=playing', 'wait 1', 'report resumed',
    'speed 200', 'jump -5', 'play', 'wait 0.3', 'report fast', 'until 20 PLAYER speed=1.00', 'wait 0.5', 'report caught',
    (& $shot 'live_3_playing'),
    'jump -10', 'pause', 'wait 2', 'report paused', 'live', 'wait 1.5', 'report golive',
    'until 90 FILE status=finished', 'wait 1', 'report finished',
    'until 30 PLAYER state=ended', 'report ended')
# nagranie: start po 3 s, 55 s lacznie, po 14 s pauza na 8 s
$rec = Start-Recorder $Recorder $dir @('--container', $Container, '--rec-delay', 3, '--rec-test', 55, '--pause-at', 14, '--pause-for', 8) 2
$s = Complete-Session (Start-Session $Exe $dir $commands $work)
Stop-Recorder $rec
$r = $s.Reports

$e1 = $r.early1.FILE; $e2 = $r.early2.FILE
Check 'na starcie lista pusta albo bez dlugosci' ($r.start.FILE.Count -eq 0 -or $r.start.FILE[0].dur -le 0.5)
Check 'dwa pliki z opisem bufora' ($e1.Count -eq 2 -and $e1[0].note -match 'Waiting for buffer: [\d.]+ of 4\.0 s') "($($e1[0].note))"
Check 'dlugosc rosnie' ($e2[0].dur -gt $e1[0].dur -or $r.opening.FILE[0].dur -gt $e1[0].dur) "($($e1[0].dur) -> $($e2[0].dur) -> $($r.opening.FILE[0].dur))"
# czas startu z pliku opisu nagrania
$sc = Get-ChildItem $dir -Filter *.json | Where-Object Name -match 'TEST_1' | Select-Object -First 1
$j = Get-Content $sc.FullName -Raw -Encoding utf8 | ConvertFrom-Json
$startPlayer = ($r.finished.FILE | Where-Object name -match 'TEST_1').start
$startFile = ([DateTimeOffset]::Parse($j.startedUtc, $inv)).ToLocalTime().AddMilliseconds($j.parts[0].startMs)
$delta = [Math]::Abs(([TimeSpan]::Parse($startPlayer) - $startFile.TimeOfDay).TotalMilliseconds)
Check 'czas rozpoczecia jak w pliku opisu' ($delta -lt 5) "($startPlayer, opis $($startFile.ToString('HH:mm:ss.fff')))"
Check 'otwarcie rosnacego pliku czeka na bufor' ($r.opening.PLAYER.state -in 'loading', 'waiting') "($($r.opening.PLAYER.state), $($r.opening.PLAYER.buffer) s)"
$p = $r.playing.PLAYER
Check 'odtwarzanie tuz za koncem rosnacego pliku' ($p.state -eq 'playing' -and $p.open -eq '1' -and (Num $p.buffer) -gt 1.5 -and (Num $p.buffer) -lt 6.5) "(bufor $($p.buffer) s)"
$adv = (Num $p.pos) - (Num $r.started.PLAYER.pos)
Check 'predkosc 100%: 4 s w 4 s' (Near $adv 4.0 0.5) ("({0:N2} s)" -f $adv)
$c = $r.mark.CLIP
Check 'marker z ostatnich 3 s od pozycji' ($c.Count -eq 1 -and (Near ($c[0].out - $c[0].in) 3.0 0.001) -and (Near $c[0].out ((Num $r.mark.PLAYER.pos) + 0.04) 0.2))  "($($c[0].in) - $($c[0].out), pozycja $($r.mark.PLAYER.pos))"
$c2 = $r.marklive.CLIP[1]
Check 'marker z ostatnich 2 s od konca nagrania' ((Near ($c2.out - $c2.in) 2.0 0.001) -and (Near $c2.out (Num $r.marklive.PLAYER.dur) 1.1) -and $c2.out -gt $c[0].out) "($($c2.in) - $($c2.out), dostepne $($r.marklive.PLAYER.dur))"
$n = $r.plnow.PL
Check 'powtorka "ostatnie 2 s" zagrana od razu po zaznaczeniu, bez czekania' ($n.state -eq 'ended' -and (Near (Num $n.pos) ($c2.out - 0.04) 0.05)) "($($n.state), pozycja $($n.pos), koniec $($c2.out))"
Check 'playlista gra niezaleznie, gdy odtwarzacz dalej idzie za koncem' ($r.plplay.PL.state -eq 'playing' -and $r.plplay.PL.clip -eq '1' -and $r.plplay.PLAYER.state -eq 'playing')
$w = $r.waiting.PLAYER
Check 'pauza nagrywania: czeka na bufor przy koncu' ($w.state -eq 'waiting' -and $w.flowing -eq '0' -and $w.open -eq '1' -and (Num $w.buffer) -lt 0.5) "(bufor $($w.buffer) s)"
$wf = $r.waiting.FILE | Where-Object name -match 'TEST_1'
Check 'pauza nagrywania: opis na liscie' ($wf.status -eq 'stalled' -and $wf.note -match 'No new data') "($($wf.note))"
$res = $r.resumed.PLAYER
Check 'po wznowieniu nagrywania gra dalej z pelnym buforem' ($res.state -eq 'playing' -and $res.flowing -eq '1' -and (Num $res.pos) -gt (Num $w.pos)) "($($w.pos) -> $($res.pos), bufor $($res.buffer))"
Check '200% przyspiesza, a po dogonieniu wraca 100%' ((Num $r.fast.PLAYER.speed) -eq 2.0 -and (Num $r.caught.PLAYER.speed) -eq 1.0 -and $r.caught.PLAYER.state -in 'playing', 'waiting' -and $r.caught.MESSAGE -match 'Caught up') "(po starcie $($r.fast.PLAYER.speed), potem $($r.caught.PLAYER.speed) $($r.caught.PLAYER.state), $($r.caught.MESSAGE))"
Check 'pauza odtwarzacza stoi w miejscu, plik rosnie dalej' ($r.paused.PLAYER.state -eq 'paused' -and (Num $r.paused.PLAYER.buffer) -gt 9) "(za koncem $($r.paused.PLAYER.buffer) s)"
Check 'LIVE wraca na koniec' ($r.golive.PLAYER.state -in 'playing', 'waiting' -and (Num $r.golive.PLAYER.buffer) -lt 6.5) "(bufor $($r.golive.PLAYER.buffer))"
$f = $r.finished.FILE | Where-Object name -match 'TEST_1'
$media = Join-Path $dir $j.parts[0].file
$j = Get-Content $sc.FullName -Raw -Encoding utf8 | ConvertFrom-Json
$ffd = @(cmd /c "ffprobe -v error -count_frames -select_streams v:0 -show_entries stream=nb_read_frames -of csv=p=0 `"$media`" 2>&1")
$expected = [int]($ffd[0] -replace '\D.*', '') / 25.0
Check 'po zakonczeniu nagrania pelna dlugosc (jak ffprobe)' ($j.clean -and (Near $f.dur $expected 0.05)) ("(lista {0} s, ffprobe {1:N2} s)" -f $f.dur, $expected)
$end = $r.ended.PLAYER
Check 'koniec zamknietego pliku: ostatnia klatka' ($end.state -eq 'ended' -and $end.open -eq '0' -and (Near (Num $end.pos) ($expected - 0.04) 0.05)) "(pozycja $($end.pos) z $($end.dur))"
Remove-TestProfile
if ($env:ISOGP_KEEP) { "pliki: $dir  $work" } else { Remove-Item $dir, $work -Recurse -Force -ErrorAction SilentlyContinue }
"Wynik: bledow $errors"
exit $errors
