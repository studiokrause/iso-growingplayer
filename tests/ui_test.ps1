# Miniatury listy plikow (srodek pliku: zamkniete MP4/MOV/MKV/TS, duze MKV/TS czytane od srodka, rosnace nagranie)
# i edytowalne skroty klawiszowe (przypisanie, przejecie klawisza, usuniecie, zapamietanie po restarcie).
# Uzycie:  tests\ui_test.ps1 [-Exe ..] [-Recorder ..] [-Shots folder]
param([string]$Exe = '', [string]$Recorder = 'D:\opencode\iso recorder\build\IsoRecorder.exe', [string]$Shots = '')
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\session.ps1"
Add-Type -AssemblyName System.Drawing
if (-not $Exe) { $Exe = "$root\build\IsoGrowingPlayer.exe" }
$dir = New-TestDir
$work = New-TestDir
$sl = { param($p) $p -replace '\\', '/' }
$shot = { param($n) if ($Shots) { "shot $(& $sl $Shots)/$n.png" } else { '# bez zrzutu' } }
# Kolor srodka miniatury: R, G albo B (pierwsza tercja filmu czerwona, srodkowa zielona, ostatnia niebieska).
function Thumb-Color([string]$png) {
    if (-not (Test-Path $png)) { return 'brak' }
    $b = [Drawing.Bitmap]::new($png)
    $c = $b.GetPixel([int]($b.Width / 2), [int]($b.Height / 2)); $size = "$($b.Width)x$($b.Height)"
    $b.Dispose()
    $name = if ($c.G -gt 90 -and $c.R -lt 80 -and $c.B -lt 80) { 'G' } elseif ($c.R -gt 150 -and $c.G -lt 80) { 'R' } elseif ($c.B -gt 150 -and $c.G -lt 80) { 'B' } else { "$($c.R),$($c.G),$($c.B)" }
    "$name $size"
}

'--- A. miniatury zamknietych plikow'
function Make([string]$file, [int]$seconds, [string[]]$codec) {
    $third = $seconds / 3
    ffmpeg -v error -y -f lavfi -i "color=red:s=1280x720:r=25:d=$third" -f lavfi -i "color=0x00a000:s=1280x720:r=25:d=$third" -f lavfi -i "color=blue:s=1280x720:r=25:d=$third" `
        -filter_complex '[0][1][2]concat=n=3:v=1:a=0,format=yuv420p' @codec -g 25 (Join-Path $dir $file)
}
$small = @('-c:v', 'libx264', '-preset', 'ultrafast')
# duzy strumien: staly bitrate z wypelnieniem, 36 s po 30 Mb/s = ok. 135 MB
$big = @('-c:v', 'libx264', '-preset', 'ultrafast', '-b:v', '30M', '-minrate', '30M', '-maxrate', '30M', '-bufsize', '15M', '-x264-params', 'nal-hrd=cbr')
foreach ($e in 'mp4', 'mov', 'mkv', 'ts') { Make "kolor_$e.$e" 9 $small }
foreach ($e in 'mp4', 'mkv', 'ts') { Make "duzy_$e.$e" 36 $big }
$made = Get-ChildItem $dir
Check 'pliki testowe (duze powyzej 96 MB)' ($made.Count -eq 7 -and @($made | Where-Object { $_.Name -like 'duzy_*' -and $_.Length -gt 100MB }).Count -eq 3) "($(($made | ForEach-Object { '{0:N0} MB' -f ($_.Length / 1MB) }) -join ', '))"
$names = $made.Name
$c = @('wait 8', 'report list') + @($names | ForEach-Object { "thumb $_ $(& $sl $work)/t_$_.png" }) + @((& $shot 'ui_thumbs'))
$s = Complete-Session (Start-Session $Exe $dir $c $work -profileName 'uitest')
foreach ($n in $names) {
    $got = Thumb-Color "$work\t_$n.png"
    Check "miniatura $n ze srodka pliku" ($got -eq 'G 160x90') "($got)"
}

'--- B. miniatura rosnacego nagrania'
Get-ChildItem $dir | Remove-Item -Force
$rec = Start-Recorder $Recorder $dir @('--container', 'mp4', '--rec-delay', 2, '--rec-test', 45, '--pattern', 100) 1
$null = Wait-Recording $dir 'mp4'
$c = @('wait 6', 'report early', "thumb TEST $(& $sl $work)/g1.png", 'wait 24', 'report late', "thumb TEST $(& $sl $work)/g2.png", (& $shot 'ui_growing'),
    'dblclick files TEST', 'wait 3', 'report gon', 'click autoPlayFiles', 'dblclick files TEST', 'wait 3', 'report goff')
$s = Complete-Session (Start-Session $Exe $dir $c $work -profileName 'uitest')
Stop-Recorder $rec 90
$g1 = "$work\g1.png"; $g2 = "$work\g2.png"
Check 'rosnacy plik ma miniature po kilku sekundach' ((Test-Path $g1) -and $s.Reports.early.FILE[0].status -eq 'growing') "($($s.Reports.early.FILE[0].status), $($s.Reports.early.FILE[0].dur) s)"
Check 'miniatura rosnacego pliku odswieza sie' ((Test-Path $g1) -and (Test-Path $g2) -and (Get-FileHash $g1).Hash -ne (Get-FileHash $g2).Hash) "($($s.Reports.late.FILE[0].dur) s)"
Check 'dwuklik w rosnace nagranie odtwarza je przy koncu' ($s.Reports.gon.PLAYER.state -in 'playing', 'waiting' -and (Num $s.Reports.gon.PLAYER.pos) -gt 15) "($($s.Reports.gon.PLAYER.state), $($s.Reports.gon.PLAYER.pos) s)"
Check 'bez auto play rosnace nagranie otwiera sie przy koncu i czeka' ($s.Reports.goff.PLAYER.state -eq 'paused' -and (Num $s.Reports.goff.PLAYER.pos) -gt 15) "($($s.Reports.goff.PLAYER.state), $($s.Reports.goff.PLAYER.pos) s)"
if ($Shots) { Copy-Item $g1, $g2 $Shots -Force -ErrorAction SilentlyContinue }

'--- C. skroty klawiszowe'
$one = (Get-ChildItem $dir -Filter *.mp4 | Select-Object -First 1).Name
$c = @('wait 2', "open $one", 'until 15 PLAYER state=paused', 'wait 0.4',
    'key Space', 'wait 0.8', 'report def1', 'key Space', 'wait 0.3', 'report def2',
    'bind toggle Ctrl+K', 'key Space', 'wait 0.6', 'report old', 'key Ctrl+K', 'wait 0.8', 'report new', 'key Ctrl+K', 'wait 0.2',
    'bind addAB K', 'seek 1', 'wait 0.2', 'a', 'seek 2', 'wait 0.2', 'b', 'key K', 'report added', 'key M', 'report removedM',
    'bind plToggle K', 'key K', 'wait 0.6', 'report taken', 'pl stop',
    'speed 100', 'bind speed50', 'key 9', 'wait 0.2', 'report none')
if ($Shots) { $c += "keys $(& $sl $Shots)/ui_keys.png" } else { $c += "keys $(& $sl $work)/ui_keys.png" }
$s = Complete-Session (Start-Session $Exe $dir $c $work -profileName 'uitest')
$r = $s.Reports
Check 'domyslnie spacja przelacza' ($r.def1.PLAYER.state -eq 'playing' -and $r.def2.PLAYER.state -eq 'paused')
Check 'po zmianie dziala nowy klawisz, stary nie' ($r.old.PLAYER.state -eq 'paused' -and $r.new.PLAYER.state -eq 'playing') "($($r.old.PLAYER.state), $($r.new.PLAYER.state))"
Check 'przypisany klawisz dodaje marker, zastapiony juz nie' ($r.added.CLIP.Count -eq 1 -and $r.removedM.CLIP.Count -eq 1)
Check 'klawisz przejety przez inne dzialanie' ($r.taken.CLIP.Count -eq 1 -and $r.taken.PL.state -eq 'playing') "($($r.taken.PL.state))"
Check 'dzialanie bez skrotu nie reaguje' ((Num $r.none.PLAYER.speed) -eq 1.0)
$stored = Get-ItemProperty 'HKCU:\Software\StudioKrause\IsoGrowingPlayer-uitest\shortcuts' -ErrorAction SilentlyContinue
Check 'zapisane tylko zmiany' ($stored.toggle -eq 'Ctrl+K' -and $stored.plToggle -eq 'K' -and $null -ne $stored.PSObject.Properties['speed50'] -and $null -eq $stored.PSObject.Properties['setA'])
# drugie uruchomienie na tym samym profilu (bez czyszczenia): skroty maja byc pamietane
$script = Join-Path $work 'again.txt'
[IO.File]::WriteAllLines($script, [string[]]@('wait 2', "open $one", 'until 15 PLAYER state=paused', 'wait 0.4', 'key Space', 'wait 0.5', 'report old', 'key Ctrl+K', 'wait 0.8', 'report new'))
$p = Start-Player $Exe @('--folder', "`"$dir`"", '--mute', '--lang', 'en', '--script', "`"$script`"") "$script.out" 'uitest'
$s2 = Complete-Session ([pscustomobject]@{ Process = $p; Out = "$script.out" })
Check 'po restarcie nowy skrot zostaje' ($s2.Reports.old.PLAYER.state -eq 'paused' -and $s2.Reports.new.PLAYER.state -eq 'playing') "($($s2.Reports.old.PLAYER.state), $($s2.Reports.new.PLAYER.state))"

'--- D. objasnienia: przyciski ze skrotami, elementy listy plikow, okno ustawien'
$shotSettings = if ($Shots) { & $sl $Shots } else { & $sl $work }
$c = @('wait 2', "open $one", 'until 15 PLAYER state=paused', 'wait 0.4', 'seek 1', 'wait 0.2', 'a', 'seek 2', 'wait 0.2', 'b', 'addab', 'pl cue 1', 'wait 0.8',
    'tip play Space', 'tip seta I', 'tip live L', 'tip speed0_25 8', 'tip speed0_50 9', 'tip speed0_100 Backspace', 'tip speed1_25 Ctrl+8',
    'tip speed1_50 Ctrl+9', 'tip speed1_100 Ctrl+Backspace', 'tip plplay Return', 'tip plnext PgDown', 'tip custom1 F1', 'tip last5 4', 'tip speed0 +5%',
    'bind toggle Ctrl+K', 'tip play Ctrl+K', 'bind monitorPlayer Ctrl+M', 'tip phones0 Ctrl+M', 'bind ndiPlayer Ctrl+N', 'wait 0.3', 'tip ndi0 Ctrl+N',
    "filetip $one p player.", "filetip $one pl playlist player.", "filetip $one bar Finished", "filetip $one duration Length", "filetip $one thumb middle",
    'bind toggle Space', 'lang pl', 'wait 1', 'tip play Skr', "filetip $one pl PL", 'lang en', 'wait 1',
    "settings $shotSettings/ui_settings.png", "remote $shotSettings/ui_remote.png")
$s = Complete-Session (Start-Session $Exe $dir $c $work -profileName 'uitest')
Check 'objasnienia przyciskow i listy zawieraja oczekiwane teksty' (@($s.Lines | Where-Object { $_ -match '^SCRIPT ERROR' }).Count -eq 0)

'--- E. zachowanie predkosci przy przechodzeniu miedzy markerami'
$mk = { param($a, $b) @("seek $a", 'wait 0.2', 'a', "seek $b", 'wait 0.2', 'b', 'addab') }
$c = @('wait 2', "open $one", 'until 15 PLAYER state=paused', 'wait 0.4') + (& $mk 1 1.96) + (& $mk 5 5.96) + (& $mk 9 9.96) + (& $mk 13 14.96) + @(
    'pl clipspeed 2 50', 'pl cue 1 play', 'until 15 PL clip=2', 'wait 0.2', 'report marker', 'pl stop',
    'pl cue 1', 'wait 0.3', 'pl speed 25', 'pl play', 'until 15 PL clip=2', 'wait 0.2', 'report kept2', 'until 15 PL clip=3', 'wait 0.2', 'report kept3',
    'key Ctrl+9', 'until 15 PL clip=4', 'wait 0.2', 'report kept4', 'pl stop',
    'pl prev', 'wait 0.4', 'report prev', 'pl speed 0', 'wait 0.2', 'pl next', 'wait 0.4', 'report zero',
    'keepspeed 0', 'pl cue 3', 'wait 0.4', 'report off', 'pl cue 1 play', 'pl speed 25', 'until 15 PL clip=2', 'wait 0.2', 'report offcut', 'pl stop',
    'keepspeed 1', 'pl cue 3', 'wait 0.4', 'report on',
    'pl clear', 'wait 0.3') + (& $mk 5 6.96) + @('pl cue 1', 'wait 0.4', 'report cleared')
$r = (Complete-Session (Start-Session $Exe $dir $c $work -profileName 'uitest')).Reports
Check 'bez recznej zmiany obowiazuje predkosc markera' ((Num $r.marker.PL.speed) -eq 0.5) "($($r.marker.PL.speed))"
Check 'reczna predkosc przechodzi na kolejne markery (takze przez ciecie)' ((Num $r.kept2.PL.speed) -eq 0.25 -and (Num $r.kept3.PL.speed) -eq 0.25) "($($r.kept2.PL.speed), $($r.kept3.PL.speed))"
Check 'skrot Ctrl+9 zmienia predkosc playlisty na 50% i ta zostaje' ((Num $r.kept4.PL.speed) -eq 0.5 -and (Num $r.prev.PL.speed) -eq 0.5) "($($r.kept4.PL.speed), $($r.prev.PL.speed))"
Check '0% nie jest zapamietywane' ((Num $r.zero.PL.speed) -eq 0.5) "($($r.zero.PL.speed))"
Check 'opcja wylaczona: predkosc z markera (cue i ciecie)' ((Num $r.off.PL.speed) -eq 1.0 -and (Num $r.offcut.PL.speed) -eq 0.5) "($($r.off.PL.speed), $($r.offcut.PL.speed))"
Check 'opcja wlaczona ponownie: wraca wybrana predkosc' ((Num $r.on.PL.speed) -eq 0.25) "($($r.on.PL.speed))"
Check 'po wyczyszczeniu listy znow predkosc markera' ((Num $r.cleared.PL.speed) -eq 1.0) "($($r.cleared.PL.speed))"

'--- F. pojedyncze pliki z dysku jako zrodla (obok folderu)'
$other = New-TestDir
foreach ($n in 'dodany.mp4', 'upuszczony.mkv') {
    ffmpeg -v error -y -f lavfi -i 'testsrc2=s=640x360:r=25:d=6' -c:v libx264 -preset ultrafast -g 25 -pix_fmt yuv420p (Join-Path $other $n)
}
Set-Content (Join-Path $other 'notatka.txt') 'to nie film'
$hash = (Get-FileHash (Join-Path $other 'dodany.mp4')).Hash
$inFolder = @(Get-ChildItem $dir -File | Where-Object Extension -in '.mp4', '.mkv', '.mov', '.ts').Count
$c = @('wait 2', 'report before', "addfile $(& $sl $other)/dodany.mp4", "dropfile $(& $sl $other)/upuszczony.mkv", "addfile $(& $sl $other)/dodany.mp4",
    'report again', "addfile $(& $sl $other)/notatka.txt", "addfile $(& $sl $other)/brak.mp4", 'wait 2.5', 'report added', 'open dodany', 'until 15 PLAYER state=paused',
    'seek 3', 'wait 0.3', 'report play', 'filetip dodany title right-click', (& $shot 'ui_files'))
$r = (Complete-Session (Start-Session $Exe $dir $c $work -profileName 'uitest')).Reports
Check 'przed dodaniem tylko pliki z folderu' ($r.before.FILE.Count -eq $inFolder) "($($r.before.FILE.Count))"
Check 'dodany i upuszczony plik sa na liscie' ($r.added.FILE.Count -eq $inFolder + 2 -and @($r.added.FILE | Where-Object { $_.name -in 'dodany.mp4', 'upuszczony.mkv' }).Count -eq 2) "($($r.added.FILE.Count))"
Check 'ten sam plik nie jest dodawany drugi raz' ($r.again.MESSAGE -match 'No new video files') "($($r.again.MESSAGE))"
Check 'dodany plik otwiera sie i przewija' ($r.play.PLAYER.file -eq 'dodany.mp4' -and (Near (Num $r.play.PLAYER.pos) 3.0 0.05)) "($($r.play.PLAYER.pos))"
# drugie uruchomienie: pliki zapamietane; usuniecie z listy nie kasuje pliku; pusty folder - zostaja same dodane
$empty = New-TestDir
$script = Join-Path $work 'files2.txt'
[IO.File]::WriteAllLines($script, [string[]]@('wait 3', 'report kept', 'removefile upuszczony', 'wait 2', 'report removed'))
$p = Start-Player $Exe @('--folder', "`"$empty`"", '--mute', '--lang', 'en', '--script', "`"$script`"") "$script.out" 'uitest'
$s2 = Complete-Session ([pscustomobject]@{ Process = $p; Out = "$script.out" })
Check 'po restarcie dodane pliki zostaja (takze z innym folderem)' ($s2.Reports.kept.FILE.Count -eq 2 -and @($s2.Reports.kept.FILE | Where-Object status -eq 'finished').Count -eq 2) "($(($s2.Reports.kept.FILE | ForEach-Object { "$($_.name) $($_.status)" }) -join ', '))"
Check 'usuniety znika z listy, plik zostaje na dysku' ($s2.Reports.removed.FILE.Count -eq 1 -and (Test-Path (Join-Path $other 'upuszczony.mkv')))
Check 'dodany plik niezmieniony (tylko odczyt)' ((Get-FileHash (Join-Path $other 'dodany.mp4')).Hash -eq $hash)
Remove-Item $other, $empty -Recurse -Force -ErrorAction SilentlyContinue

'--- G. auto play po dwukliku: osobno lista plikow i playlista'
$c = @('wait 2', "dblclick files $one", 'wait 1.5', 'report defFile', 'pause') + (& $mk 1 3.96) + (& $mk 5 7.96) + @(
    'dblclick clips 2', 'wait 1', 'report defList', 'pl stop',
    'click autoPlayFiles', "dblclick files $one", 'wait 1.5', 'report filesOff', 'dblclick clips 1', 'wait 1', 'report listStillOn', 'pl stop',
    'click autoPlayFiles', 'click autoPlayList', 'dblclick clips 2', 'wait 1', 'report listOff', "dblclick files $one", 'wait 1.5', 'report filesOn',
    'tip autoPlayFiles waits for PLAY', 'tip autoPlayList waits for PLAY', (& $shot 'ui_autoplay'))
$r = (Complete-Session (Start-Session $Exe $dir $c $work -profileName 'uitest')).Reports
Check 'domyslnie dwuklik w nagranie je odtwarza' ($r.defFile.PLAYER.state -eq 'playing' -and (Num $r.defFile.PLAYER.pos) -gt 0.5) "($($r.defFile.PLAYER.state), $($r.defFile.PLAYER.pos) s)"
Check 'domyslnie dwuklik w marker go odtwarza' ($r.defList.PL.state -eq 'playing' -and $r.defList.PL.clip -eq '2') "($($r.defList.PL.state), $($r.defList.PL.clip))"
Check 'lista plikow bez auto play: otwarte na pierwszej klatce' ($r.filesOff.PLAYER.state -eq 'paused' -and (Num $r.filesOff.PLAYER.pos) -lt 0.05) "($($r.filesOff.PLAYER.state), $($r.filesOff.PLAYER.pos) s)"
Check 'opcje sa niezalezne: playlista nadal odtwarza' ($r.listStillOn.PL.state -eq 'playing') "($($r.listStillOn.PL.state))"
Check 'playlista bez auto play: marker ustawiony i czeka' ($r.listOff.PL.state -eq 'paused' -and $r.listOff.PL.clip -eq '2') "($($r.listOff.PL.state), $($r.listOff.PL.clip))"
Check 'lista plikow wlaczona ponownie odtwarza' ($r.filesOn.PLAYER.state -eq 'playing') "($($r.filesOn.PLAYER.state))"
$script = Join-Path $work 'auto2.txt'
[IO.File]::WriteAllLines($script, [string[]]@('wait 2', 'dblclick clips 1', 'wait 1', "dblclick files $one", 'wait 1.5', 'report again'))
$p = Start-Player $Exe @('--folder', "`"$dir`"", '--mute', '--lang', 'en', '--script', "`"$script`"") "$script.out" 'uitest'
$s2 = Complete-Session ([pscustomobject]@{ Process = $p; Out = "$script.out" })
Check 'po restarcie obie opcje zapamietane' ($s2.Reports.again.PL.state -eq 'paused' -and $s2.Reports.again.PLAYER.state -eq 'playing') "($($s2.Reports.again.PL.state), $($s2.Reports.again.PLAYER.state))"

Remove-TestProfile 'uitest'
if ($env:ISOGP_KEEP) { "pliki: $dir  $work" } else { Remove-Item $dir, $work -Recurse -Force -ErrorAction SilentlyContinue }
"Wynik: bledow $errors"
exit $errors
