# Wszystkie funkcje okna na nagraniu z ISO Recordera (2 kanaly, MP4 growing, podzial po 20 s): kontrolki, predkosc,
# punkty A/B, markery z ostatnich N s, playlista, skroty klawiszowe, przyciski, os czasu, jezyk, czesci nagrania,
# zmiana nazwy pliku otwartego w programie, tylko-do-odczytu (sumy kontrolne plikow).
# Uzycie:  tests\app_test.ps1 [-Exe ..] [-Recorder ..] [-Shots folder]
param([string]$Exe = '', [string]$Recorder = 'D:\opencode\iso recorder\build\IsoRecorder.exe', [string]$Shots = '')
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\session.ps1"
if (-not $Exe) { $Exe = "$root\build\IsoGrowingPlayer.exe" }
$dir = New-TestDir
$work = New-TestDir
$rec = Start-Recorder $Recorder $dir @('--container', 'mp4', '--rec-delay', 3, '--split-every', 20, '--rec-test', 40, '--pattern', 100) 2
Stop-Recorder $rec 90
$files = Get-ChildItem $dir -Filter *.mp4 | Sort-Object Name
Check 'nagranie testowe: 2 kanaly po 2 czesci' ($files.Count -ge 4) "($($files.Count) plikow)"
$hashes = @{}; foreach ($f in $files) { $hashes[$f.FullName] = (Get-FileHash $f.FullName).Hash }
$one = ($files | Where-Object Name -match '_TEST_1_.*_001').Name
$two = ($files | Where-Object Name -match '_TEST_1_.*_002').Name
$sl = { param($p) $p -replace '\\', '/' }
$shot = { param($n) if ($Shots) { "shot $(& $sl $Shots)/$n.png" } else { '# bez zrzutu' } }
function Duration($file) { [double]::Parse((ffprobe -v error -select_streams v:0 -show_entries stream=duration -of csv=p=0 "$file"), $inv) }
function Open-File($name) { "open $name"; 'until 15 PLAYER state=paused'; 'wait 0.4' }

'--- A. odtwarzacz: kontrolki i predkosc'
$c = @('wait 2', 'report list') + (Open-File $one) + @(
    'report opened', 'seek 5', 'wait 0.3', 'report seek', 'step 1', 'wait 0.2', 'report step1', 'step -2', 'wait 0.2', 'report step2',
    'jump 1', 'wait 0.2', 'report jump1', 'jump -5', 'wait 0.2', 'report jump2', 'end', 'wait 0.3', 'report toend', 'seek 0', 'wait 0.2', 'report home',
    'seek 5', 'speed 50', 'play', 'wait 0.2', 'report s50a', 'wait 4', 'report s50b',
    'speed 200', 'wait 0.2', 'report s200a', 'wait 3', 'report s200b',
    'speed 0', 'wait 0.2', 'report s0a', 'wait 1.5', 'report s0b',
    'speed 25', 'wait 0.2', 'report s25a', 'wait 4', 'report s25b', 'speed 100', 'wait 0.2', 'report s100a', 'wait 3', 'report s100b',
    'speed 500', 'wait 0.2', 'report smax', 'speed 100', 'pause', 'wait 0.2', 'report paused', 'wait 1', 'report paused2')
$r = (Complete-Session (Start-Session $Exe $dir $c $work)).Reports
$files1 = $r.list.FILE
$match = @($files1 | Where-Object { $_.status -eq 'finished' -and (Near $_.dur (Duration (Join-Path $dir $_.name)) 0.05) }).Count
Check 'lista: 4 pliki zamkniete, dlugosci jak ffprobe' ($files1.Count -eq 4 -and $match -eq 4) "($(($files1.dur) -join ', '))"
$t1 = ($files1 | Where-Object name -eq $one).start; $t2 = ($files1 | Where-Object name -eq $two).start
$j = Get-ChildItem $dir -Filter *TEST_1*.json | ForEach-Object { Get-Content $_.FullName -Raw -Encoding utf8 | ConvertFrom-Json }
$gap = ($j.parts[1].startMs - $j.parts[0].startMs) / 1000
Check 'czas startu drugiej czesci wg pliku opisu' (Near (([TimeSpan]::Parse($t2) - [TimeSpan]::Parse($t1)).TotalSeconds) $gap 0.01) "($t1, $t2, odstep $gap s)"
Check 'otwarty zamkniety plik: pauza na poczatku' ($r.opened.PLAYER.state -eq 'paused' -and (Num $r.opened.PLAYER.pos) -eq 0 -and $r.opened.PLAYER.file -eq $one)
Check 'przewiniecie do 5 s, klatka 125' ((Near (Num $r.seek.PLAYER.pos) 5.0) -and $r.seek.PLAYER.frame -eq '125') "($($r.seek.PLAYER.pos), klatka $($r.seek.PLAYER.frame))"
Check 'klatka naprzod i dwie wstecz' ($r.step1.PLAYER.frame -eq '126' -and $r.step2.PLAYER.frame -eq '124') "($($r.step1.PLAYER.frame), $($r.step2.PLAYER.frame))"
Check 'skok +1 s i -5 s' ((Near (Num $r.jump1.PLAYER.pos) 5.96) -and (Near (Num $r.jump2.PLAYER.pos) 0.96)) "($($r.jump1.PLAYER.pos), $($r.jump2.PLAYER.pos))"
Check 'koniec i poczatek pliku' ((Near (Num $r.toend.PLAYER.pos) ((Num $r.toend.PLAYER.dur) - 0.04) 0.001) -and (Num $r.home.PLAYER.pos) -eq 0) "($($r.toend.PLAYER.pos))"
foreach ($k in @(@('s50', 4, 0.5), @('s200', 3, 2.0), @('s25', 4, 0.25), @('s100', 3, 1.0))) {
    $d = (Num $r."$($k[0])b".PLAYER.pos) - (Num $r."$($k[0])a".PLAYER.pos); $want = $k[1] * $k[2]
    Check ("predkosc {0,3}%: w {1} s przesuniecie {2:N2} s" -f ($k[2] * 100), $k[1], $d) (Near $d $want (0.12 + $want * 0.04)) "(oczekiwane ok. $want)"
}
Check 'predkosc 0%: stoi, stan odtwarzania' ($r.s0a.PLAYER.pos -eq $r.s0b.PLAYER.pos -and $r.s0b.PLAYER.state -eq 'playing') "($($r.s0b.PLAYER.pos))"
Check 'predkosc ograniczona do 200%' ((Num $r.smax.PLAYER.speed) -eq 2.0)
Check 'pauza stoi' ($r.paused.PLAYER.pos -eq $r.paused2.PLAYER.pos -and $r.paused2.PLAYER.state -eq 'paused')

'--- B. punkty A/B i markery z ostatnich N s'
$c = @('wait 2') + (Open-File $one) + @(
    'seek 2', 'wait 0.2', 'a', 'seek 3.96', 'wait 0.2', 'b', 'report ab',
    'playab', 'wait 0.5', 'report abplay', 'until 10 PLAYER state=ended', 'report abend',
    'loop', 'wait 5', 'report abloop1', 'wait 0.73', 'report abloop2', 'loop', 'pause', 'addab', 'report abadd', 'clearab', 'report abclear',
    'addab', 'report abnone', 'pl clear', 'seek 18', 'wait 0.2',
    'last 1', 'last 2', 'last 3', 'last 5', 'last 10', 'last 15', 'last 30',
    'custom-set 1 4', 'custom-set 2 6.5', 'custom-set 3 8', 'custom-set 4 12', 'custom 1', 'custom 2', 'custom 3', 'custom 4', 'report lasts',
    (& $shot 'app_markers'), 'pl clear', 'from live', 'seek 2', 'wait 0.2', 'last 5', 'report fromlive')
$r = (Complete-Session (Start-Session $Exe $dir $c $work)).Reports
Check 'A = 2.00, B obejmuje klatke 3.96' ((Near $r.ab.AB.a 2.0) -and (Near $r.ab.AB.b 4.0)) "($($r.ab.AB.a), $($r.ab.AB.b))"
Check 'PLAY A-B gra w odcinku' ($r.abplay.PLAYER.state -eq 'playing' -and (Num $r.abplay.PLAYER.pos) -ge 2.0 -and (Num $r.abplay.PLAYER.pos) -lt 3.0) "($($r.abplay.PLAYER.pos))"
Check 'PLAY A-B konczy sie na ostatniej klatce odcinka' (Near (Num $r.abend.PLAYER.pos) 3.96) "($($r.abend.PLAYER.pos))"
Check 'powtarzanie A-B' ($r.abloop1.PLAYER.state -eq 'playing' -and $r.abloop2.PLAYER.state -eq 'playing' -and @($r.abloop1.PLAYER, $r.abloop2.PLAYER | Where-Object { (Num $_.pos) -ge 2.0 -and (Num $_.pos) -lt 4.0 }).Count -eq 2 -and $r.abloop1.PLAYER.pos -ne $r.abloop2.PLAYER.pos) "($($r.abloop1.PLAYER.pos), $($r.abloop2.PLAYER.pos))"
Check 'A-B dodane do playlisty' ($r.abadd.CLIP.Count -eq 1 -and (Near $r.abadd.CLIP[0].in 2.0) -and (Near $r.abadd.CLIP[0].out 4.0) -and $r.abadd.CLIP[0].file -eq $one)
Check 'wyczyszczone punkty; bez nich nic sie nie dodaje' ($r.abclear.AB.a -eq -1 -and $r.abnone.CLIP.Count -eq 1 -and $r.abnone.MESSAGE -match 'Set points A and B') "($($r.abnone.MESSAGE))"
$want = 1, 2, 3, 5, 10, 15, 30, 4, 6.5, 8, 12
$got = $r.lasts.CLIP
$ok = $got.Count -eq 11
for ($i = 0; $ok -and $i -lt 11; $i++) { $ok = (Near $got[$i].out 18.04) -and (Near $got[$i].in ([Math]::Max(0.0, 18.04 - $want[$i]))) }
Check 'ostatnie 1,2,3,5,10,15,30 s i C1-C4 od pozycji (30 s skrocone do dostepnych)' $ok "($(($got | ForEach-Object { '{0:N2}' -f ($_.out - $_.in) }) -join ' '))"
$fl = $r.fromlive.CLIP[0]
Check 'ostatnie 5 s od konca pliku (tryb LIVE)' ((Near $fl.out (Num $r.fromlive.PLAYER.dur)) -and (Near ($fl.out - $fl.in) 5.0)) "($($fl.in) - $($fl.out))"

'--- C. playlista'
$pl = Join-Path $work 'powtorki.isoplaylist.json'
$mk = { param($a, $b) @("seek $a", 'wait 0.2', 'a', "seek $b", 'wait 0.2', 'b', 'addab') }
$c = @('wait 2') + (Open-File $one) + (& $mk 2 2.96) + (& $mk 10 11.46) + (& $mk 5 5.96) + @(
    'pl clipspeed 3 50', 'report made', 'pl cue 1', 'wait 0.5', 'report cued',
    'pl play', 'until 10 PL clip=2', 'report at2', 'until 10 PL clip=3', 'report at3', (& $shot 'app_playlist'), 'until 10 PL state=ended', 'report plend', 'wait 0.5', 'report plend2',
    'pl loop 1', 'pl cue 3 play', 'until 10 PL clip=1', 'report looped', 'pl loop 0',
    'pl auto 0', 'pl cue 1 play', 'until 10 PL state=ended', 'report noauto', 'pl auto 1',
    'pl cue 1', 'wait 0.3', 'pl next', 'wait 0.3', 'report next', 'pl prev', 'wait 0.3', 'report prev',
    'pl cue 2 play', 'wait 0.6', 'pl pause', 'wait 0.2', 'report plpause', 'wait 0.5', 'report plpause2', 'pl stop', 'wait 0.4', 'report plstop',
    'pl speed 25', 'pl cue 1 play', 'pl speed 25', 'wait 1.5', 'report plslow', 'pl stop',
    'pl move 3 1', 'report moved', "pl save $(& $sl $pl)", 'pl remove 2', 'report removed',
    'seek 7', 'wait 0.2', 'a', 'seek 8.96', 'wait 0.2', 'b', 'pl update 1', 'report updated',
    'pl clear', 'wait 0.3', 'report cleared', "pl load $(& $sl $pl)", 'wait 0.3', 'report loaded',
    'seek 0', 'wait 0.2', 'pl toplayer 3', 'wait 0.8', 'report toplayer',
    'pl clear', 'seek 3', 'wait 0.2', 'a', 'seek 3.96', 'wait 0.2', 'b', 'addab', 'pl loop 1', 'pl cue 1 play', 'wait 3.5', 'report one1', 'wait 0.43', 'report one2', 'pl loop 0', 'pl stop')
$r = (Complete-Session (Start-Session $Exe $dir $c $work)).Reports
Check 'trzy markery, trzeci 50%' ($r.made.CLIP.Count -eq 3 -and $r.made.CLIP[2].speed -eq 0.5)
Check 'przygotowanie klipu: pierwsza klatka, pauza' ($r.cued.PL.state -eq 'paused' -and (Near (Num $r.cued.PL.pos) 2.0) -and $r.cued.PL.frame -eq '50') "($($r.cued.PL.pos))"
Check 'automatyczne przejscie 1 -> 2 -> 3' ($r.at2.PL.state -eq 'playing' -and (Num $r.at2.PL.pos) -ge 10.0 -and (Num $r.at2.PL.pos) -lt 10.5 -and (Num $r.at3.PL.pos) -ge 5.0 -and (Num $r.at3.PL.pos) -lt 5.5) "($($r.at2.PL.pos), $($r.at3.PL.pos))"
Check 'predkosc z markera' ((Num $r.at3.PL.speed) -eq 0.5 -and (Num $r.at2.PL.speed) -eq 1.0)
Check 'koniec listy: stoi na ostatniej klatce' ((Near (Num $r.plend.PL.pos) 5.96) -and $r.plend2.PL.pos -eq $r.plend.PL.pos) "($($r.plend.PL.pos))"
Check 'odtwarzacz i playlista niezalezne (player stoi na swojej pozycji)' ((Near (Num $r.plend.PLAYER.pos) 5.96 0.01) -and $r.plend.PLAYER.state -eq 'paused')
Check 'petla listy: po ostatnim pierwszy' ($r.looped.PL.state -eq 'playing' -and (Num $r.looped.PL.pos) -ge 2.0 -and (Num $r.looped.PL.pos) -lt 2.5)
Check 'bez AUTO NEXT zatrzymuje sie po klipie' ($r.noauto.PL.clip -eq '1' -and (Near (Num $r.noauto.PL.pos) 2.96)) "($($r.noauto.PL.pos))"
Check 'nastepny i poprzedni' ($r.next.PL.clip -eq '2' -and $r.next.PL.state -eq 'paused' -and $r.prev.PL.clip -eq '1')
Check 'pauza i stop (powrot na punkt wejscia)' ($r.plpause.PL.pos -eq $r.plpause2.PL.pos -and (Num $r.plpause.PL.pos) -gt 10.2 -and (Near (Num $r.plstop.PL.pos) 10.0) -and $r.plstop.PL.state -eq 'paused') "($($r.plpause.PL.pos) -> $($r.plstop.PL.pos))"
$adv = (Num $r.plslow.PL.pos) - 2.0
Check 'suwak predkosci playlisty (25% przez 1,5 s)' (Near $adv 0.375 0.12) ("({0:N2} s)" -f $adv)
Check 'przesuniecie markera 3 na 1' ($r.moved.CLIP[0].name -eq 'M003' -and $r.moved.CLIP[1].name -eq 'M001') "($(($r.moved.CLIP.name) -join ' '))"
Check 'usuniecie markera' ($r.removed.CLIP.Count -eq 2 -and ($r.removed.CLIP.name -join ' ') -eq 'M003 M002')
Check 'zmiana punktow markera z A-B' ((Near $r.updated.CLIP[0].in 7.0) -and (Near $r.updated.CLIP[0].out 9.0)) "($($r.updated.CLIP[0].in) - $($r.updated.CLIP[0].out))"
$same = $r.loaded.CLIP.Count -eq 3
for ($i = 0; $same -and $i -lt 3; $i++) { $a = $r.moved.CLIP[$i]; $b = $r.loaded.CLIP[$i]; $same = $a.name -eq $b.name -and $a.in -eq $b.in -and $a.out -eq $b.out -and $a.speed -eq $b.speed -and $a.file -eq $b.file -and $a.time -eq $b.time }
Check 'zapis i wczytanie playlisty: identyczna' ($r.cleared.CLIP.Count -eq 0 -and $same)
$json = Get-Content $pl -Raw -Encoding utf8 | ConvertFrom-Json
Check 'plik playlisty: schemat i sciezki wzgledne albo pelne' ($json.schema -eq 'isogp.playlist' -and $json.clips.Count -eq 3)
Check 'marker do odtwarzacza: pozycja i A-B' ((Near (Num $r.toplayer.PLAYER.pos) 10.0) -and (Near $r.toplayer.AB.a 10.0) -and (Near $r.toplayer.AB.b 11.48)) "($($r.toplayer.PLAYER.pos), $($r.toplayer.AB.a)-$($r.toplayer.AB.b))"

Check 'petla listy z jednym markerem gra dalej po kilku powtorzeniach' ($r.one1.PL.state -eq 'playing' -and $r.one2.PL.state -eq 'playing' -and $r.one1.PL.pos -ne $r.one2.PL.pos -and (Num $r.one2.PL.pos) -ge 3.0 -and (Num $r.one2.PL.pos) -lt 4.0) "($($r.one1.PL.pos), $($r.one2.PL.pos))"

'--- D. klawiatura, przyciski, mysz'
$c = @('wait 2') + (Open-File $one) + @(
    'mouse timeline0 0.5', 'wait 0.3', 'report mouse',
    'seek 5', 'key Right', 'wait 0.2', 'report kright', 'key Shift+Right', 'wait 0.2', 'report kshift', 'key Ctrl+Left', 'wait 0.2', 'report kctrl',
    'key Home', 'wait 0.2', 'report khome', 'seek 6', 'wait 0.2', 'key I', 'seek 7', 'wait 0.2', 'key O', 'key M', 'key 3', 'key F2', 'report kmarks',
    'key X', 'report kclear', 'key 8', 'wait 0.2', 'report k25', 'key 9', 'wait 0.2', 'report k50', 'key +', 'wait 0.2', 'report kplus', 'key Backspace', 'wait 0.2', 'report k100',
    'key Space', 'wait 0.8', 'report kplay', 'key Space', 'wait 0.2', 'report kpause', 'key End', 'wait 0.3', 'report kend',
    'pl cue 1', 'wait 0.3', 'key Return', 'wait 0.6', 'report kplplay', 'key .', 'wait 0.3', 'report kplstop', 'key PgDown', 'wait 0.3', 'report kpgdn', 'pl select 3', 'key Delete', 'report kdel',
    'pl clear', 'click home', 'wait 0.2', 'click fwd5', 'wait 0.2', 'click fwd1', 'wait 0.2', 'click back1', 'wait 0.2', 'click stepfwd', 'wait 0.2', 'report btnpos',
    'click seta', 'click fwd1', 'wait 0.3', 'click setb', 'click addab', 'click last5', 'click last30', 'click custom1', 'report btnmarks',
    'click from', 'click last2', 'report btnfrom', 'click from',
    'click speed0_50', 'wait 0.2', 'report btnspeed', 'click speed0_100', 'click play', 'wait 0.6', 'report btnplay', 'click play', 'wait 0.2',
    'pl cue 1', 'wait 0.3', 'click plplay', 'wait 0.5', 'report btnplplay', 'click plnext', 'wait 0.3', 'report btnnext', 'click plstop', 'wait 0.2', 'click plprev', 'wait 0.3', 'report btnprev',
    'click speed1_25', 'wait 0.2', 'report btnplspeed', 'pl select 2', 'click plremove', 'report btnremove')
$r = (Complete-Session (Start-Session $Exe $dir $c $work)).Reports
Check 'klik w polowe osi czasu' (Near (Num $r.mouse.PLAYER.pos) ((Num $r.mouse.PLAYER.dur) / 2) 0.05) "($($r.mouse.PLAYER.pos))"
Check 'strzalki: klatka, 1 s, 5 s; Home' ((Near (Num $r.kright.PLAYER.pos) 5.04) -and (Near (Num $r.kshift.PLAYER.pos) 6.04) -and (Near (Num $r.kctrl.PLAYER.pos) 1.04) -and (Num $r.khome.PLAYER.pos) -eq 0) "($($r.kright.PLAYER.pos), $($r.kshift.PLAYER.pos), $($r.kctrl.PLAYER.pos))"
Check 'I, O, M, 3, F2 - trzy markery (A-B, 3 s, C2=8 s)' ($r.kmarks.CLIP.Count -eq 3 -and (Near ($r.kmarks.CLIP[0].out - $r.kmarks.CLIP[0].in) 1.04) -and (Near ($r.kmarks.CLIP[1].out - $r.kmarks.CLIP[1].in) 3.0) -and (Near ($r.kmarks.CLIP[2].out - $r.kmarks.CLIP[2].in) 7.04 1.0)) "($(($r.kmarks.CLIP | ForEach-Object { '{0:N2}' -f ($_.out - $_.in) }) -join ' '))"
Check 'X czysci; 8, 9, +, Backspace ustawiaja predkosc' ($r.kclear.AB.a -eq -1 -and (Num $r.k25.PLAYER.speed) -eq 0.25 -and (Num $r.k50.PLAYER.speed) -eq 0.5 -and (Num $r.kplus.PLAYER.speed) -eq 0.55 -and (Num $r.k100.PLAYER.speed) -eq 1.0)
Check 'spacja i End' ($r.kplay.PLAYER.state -eq 'playing' -and $r.kpause.PLAYER.state -eq 'paused' -and (Near (Num $r.kend.PLAYER.pos) ((Num $r.kend.PLAYER.dur) - 0.04) 0.01)) "($($r.kplay.PLAYER.state), $($r.kpause.PLAYER.state), $($r.kend.PLAYER.pos))"
Check 'Enter, kropka, PageDown, Delete w playliscie' ($r.kplplay.PL.state -eq 'playing' -and $r.kplstop.PL.state -eq 'paused' -and $r.kpgdn.PL.clip -eq '2' -and $r.kdel.CLIP.Count -eq 2)
Check 'przyciski przewijania' (Near (Num $r.btnpos.PLAYER.pos) 5.04) "($($r.btnpos.PLAYER.pos))"
Check 'przyciski A, B, dodaj, 5 s, 30 s, C1' ($r.btnmarks.CLIP.Count -eq 4) "($($r.btnmarks.CLIP.Count))"
Check 'przelacznik LIVE/pozycja' (Near $r.btnfrom.CLIP[4].out (Num $r.btnfrom.PLAYER.dur))
Check 'przyciski predkosci i PLAY' ((Num $r.btnspeed.PLAYER.speed) -eq 0.5 -and $r.btnplay.PLAYER.state -eq 'playing')
Check 'przyciski playlisty' ($r.btnplplay.PL.state -eq 'playing' -and $r.btnnext.PL.clip -eq '2' -and $r.btnprev.PL.clip -eq '1' -and (Num $r.btnplspeed.PL.speed) -eq 0.25 -and $r.btnremove.CLIP.Count -eq 4)

'--- E. czesci nagrania, jezyk w trakcie, LIVE na zamknietym, odsluch, zmiana nazwy otwartego pliku'
$renamed = Join-Path $dir 'zmieniona_nazwa.mp4'
$c = @('wait 2') + (Open-File $one) + @(
    'seek 18', 'play', 'until 10 PLAYER _002.mp4', 'wait 0.7', 'report part2',
    'pause') + (Open-File $one) + @('live', 'wait 1', 'report live',
    "open $one", 'wait 0.5', 'seek 2', 'volume 0', 'monitor 0', 'play', 'wait 1', 'lang pl', 'wait 1.5', 'report lang', (& $shot 'app_pl'),
    'lang de', 'wait 1', (& $shot 'app_de'), 'lang es', 'wait 0.6', (& $shot 'app_es'), 'lang it', 'wait 0.6', (& $shot 'app_it'), 'lang fr', 'wait 0.6', (& $shot 'app_fr'), 'lang en', 'wait 0.6',
    'report monitor', 'monitor -1', 'seek 1', 'speed 25', 'play', 'echo RENAME', 'wait 4', 'report renamed', 'wait 1', 'report renamed2')
$s = Start-Session $Exe $dir $c $work
$sw = [Diagnostics.Stopwatch]::StartNew(); $done = $false; $renameError = ''
while (-not $done -and $sw.Elapsed.TotalSeconds -lt 90 -and -not $s.Process.HasExited) {
    Start-Sleep -Milliseconds 250
    if ((Get-Content $s.Out -ErrorAction SilentlyContinue) -contains 'RENAME') {
        Start-Sleep 1
        try { Rename-Item (Join-Path $dir $one) 'zmieniona_nazwa.mp4' -ErrorAction Stop } catch { $renameError = "$_" }
        $done = $true
    }
}
$r = (Complete-Session $s).Reports
Check 'po koncu czesci 1 gra czesc 2' ($r.part2.PLAYER.file -eq $two -and $r.part2.PLAYER.state -eq 'playing' -and (Num $r.part2.PLAYER.pos) -lt 2.0) "($($r.part2.PLAYER.pos))"
Check 'LIVE na pierwszej czesci przechodzi do konca ostatniej' ($r.live.PLAYER.file -eq $two -and (Num $r.live.PLAYER.pos) -gt 19.0) "($($r.live.PLAYER.file) $($r.live.PLAYER.pos))"
Check 'zmiana jezyka nie przerywa odtwarzania' ($r.lang.PLAYER.state -eq 'playing' -and (Num $r.lang.PLAYER.pos) -gt 3.5) "($($r.lang.PLAYER.pos))"
Check 'odsluch na karcie (glosnosc 0) bez bledow' ($r.monitor.PLAYER.state -in 'playing', 'ended' -and $r.monitor.MESSAGE -notmatch 'fail|error')
Check 'nazwe otwartego pliku da sie zmienic' ($done -and -not $renameError -and (Test-Path $renamed)) $renameError
Check 'odtwarzanie trwa po zmianie nazwy' ((Num $r.renamed2.PLAYER.pos) -gt (Num $r.renamed.PLAYER.pos) -and $r.renamed2.PLAYER.state -eq 'playing') "($($r.renamed.PLAYER.pos) -> $($r.renamed2.PLAYER.pos))"
if (Test-Path $renamed) { Rename-Item $renamed $one }
$changed = @($files | Where-Object { (Get-FileHash $_.FullName).Hash -ne $hashes[$_.FullName] }).Count
Check 'pliki nagran niezmienione (tylko odczyt)' ($changed -eq 0) "(zmienionych $changed)"
Remove-TestProfile
if ($env:ISOGP_KEEP) { "pliki: $dir  $work" } else { Remove-Item $dir, $work -Recurse -Force -ErrorAction SilentlyContinue }
"Wynik: bledow $errors"
exit $errors
