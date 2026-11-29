# Sytuacje nietypowe: zwykly MP4 (nie growing) w trakcie nagrywania, uszkodzone i puste pliki w folderze,
# ISO Recorder zabity w trakcie nagrania, usuniecie pliku otwartego w odtwarzaczu, pusty folder, nieistniejacy folder.
# Uzycie:  tests\robust_test.ps1 [-Exe ..] [-Recorder ..]
param([string]$Exe = '', [string]$Recorder = 'D:\opencode\iso recorder\build\IsoRecorder.exe')
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\session.ps1"
if (-not $Exe) { $Exe = "$root\build\IsoGrowingPlayer.exe" }

'--- A. zwykly MP4 i smieci w folderze'
$dir = New-TestDir; $work = New-TestDir
[IO.File]::WriteAllBytes("$dir\pusty.mp4", @())
$junk = New-Object byte[] 200000; (New-Object Random 7).NextBytes($junk); [IO.File]::WriteAllBytes("$dir\smieci.mp4", $junk)
$junk[0] = 0x1a; $junk[1] = 0x45; $junk[2] = 0xdf; $junk[3] = 0xa3; [IO.File]::WriteAllBytes("$dir\smieci.mkv", $junk)
$junk[0] = 0x47; $junk[188] = 0x47; $junk[376] = 0x47; [IO.File]::WriteAllBytes("$dir\smieci.ts", $junk)
Set-Content "$dir\obcy.json" '{"schema":"cos innego"'
$saved = $env:PATH; $env:PATH = "$qtBin;$gstBin;$saved"; $env:ISOREC_PROFILE = 'isogptest'
$rec = Start-Process $Recorder -ArgumentList @('--demo', 1, '--lang', 'en', '--out', "`"$dir`"", '--container', 'mp4', '--rec-delay', 3, '--rec-test', 14) -PassThru
$env:PATH = $saved; $env:ISOREC_PROFILE = $null
$c = @('until 20 FILE TEST_1', 'wait 7', 'report during', 'open TEST_1', 'wait 0.5', 'report openbad', 'open smieci.mp4', 'wait 0.5', 'open smieci.mkv', 'wait 0.5', 'open smieci.ts', 'wait 0.5',
    'open pusty.mp4', 'wait 0.5', 'play', 'wait 1', 'report junk', 'last 5', 'addab', 'playab', 'pl play', 'report junk2', 'until 40 FILE status=finished dur=1', 'wait 1', 'report after',
    'open TEST_1', 'until 15 PLAYER state=paused', 'play', 'wait 1', 'report played')
$s = Complete-Session (Start-Session $Exe $dir $c $work)
Stop-Recorder $rec
$r = $s.Reports
$f = $r.during.FILE | Where-Object name -match 'TEST_1'
Check 'zwykly MP4 w trakcie nagrywania: opis zamiast dlugosci' ($f.status -eq 'unreadable' -and $f.note -match 'Cannot be read') "($($f.status): $($f.note))"
Check 'proba otwarcia daje komunikat, program dziala' ($r.openbad.PLAYER.state -eq 'empty' -and $r.openbad.MESSAGE -match 'Cannot be read') "($($r.openbad.MESSAGE))"
$bad = @($r.junk.FILE | Where-Object { $_.name -match 'smieci|pusty' })
Check 'uszkodzone i puste pliki: na liscie jako nieczytelne, bez dlugosci' ($bad.Count -eq 4 -and @($bad | Where-Object { $_.dur -le 0 }).Count -eq 4) "($(($bad | ForEach-Object { $_.name + '=' + $_.status }) -join ', '))"
Check 'po zakonczeniu nagrania zwykly MP4 gra' ($r.played.PLAYER.state -eq 'playing' -and (Num $r.played.PLAYER.pos) -gt 0.5) "($($r.played.PLAYER.pos) z $($r.played.PLAYER.dur))"
Remove-Item $dir, $work -Recurse -Force -ErrorAction SilentlyContinue

'--- B. ISO Recorder zabity w trakcie nagrania, usuniecie otwartego pliku'
$dir = New-TestDir; $work = New-TestDir
$rec = Start-Recorder $Recorder $dir @('--container', 'mkv', '--rec-delay', 3, '--rec-test', 60) 1
$c = @('until 20 FILE TEST_1', 'wait 4', 'open TEST_1 live', 'until 15 PLAYER state=playing', 'echo KILL', 'until 20 FILE status=stalled', 'until 20 PLAYER state=waiting', 'wait 0.5', 'report stalled',
    'seek 1', 'wait 1', 'report replay', 'echo DELETE', 'wait 4', 'report deleted', 'seek 2', 'wait 0.5', 'play', 'wait 1', 'report deleted2')
$s = Start-Session $Exe $dir $c $work
$sw = [Diagnostics.Stopwatch]::StartNew(); $step = 0; $removeError = ''
while ($sw.Elapsed.TotalSeconds -lt 90 -and -not $s.Process.HasExited -and $step -lt 2) {
    Start-Sleep -Milliseconds 150
    $o = @(Get-Content $s.Out -ErrorAction SilentlyContinue)
    if ($step -eq 0 -and $o -contains 'KILL') { Start-Sleep 3; $rec.Kill(); $step = 1 }
    elseif ($step -eq 1 -and $o -contains 'DELETE') { Start-Sleep 1; try { Get-ChildItem $dir -Filter *.mkv | Remove-Item -ErrorAction Stop } catch { $removeError = "$_" }; $step = 2 }
}
$s = Complete-Session $s
$r = $s.Reports
Check 'po zabiciu nagrywania: plik "brak danych", odtwarzacz czeka na koncu' ($r.stalled.PLAYER.state -eq 'waiting' -and $r.stalled.FILE[0].status -eq 'stalled') "($($r.stalled.FILE[0].note))"
Check 'material sprzed awarii daje sie odtwarzac' ($r.replay.PLAYER.state -eq 'playing' -and (Num $r.replay.PLAYER.pos) -gt 1.2) "($($r.replay.PLAYER.pos) z $($r.replay.PLAYER.dur))"
Check 'otwarty plik da sie usunac' ($step -eq 2 -and -not $removeError -and -not (Get-ChildItem $dir -Filter *.mkv)) $removeError
Check 'usuniety plik znika z listy, program dziala' ($r.deleted.FILE.Count -eq 0 -and $r.deleted2.PLAYER.state -ne $null) "($($r.deleted2.PLAYER.state))"
Remove-Item $dir, $work -Recurse -Force -ErrorAction SilentlyContinue

'--- C. pusty i nieistniejacy folder'
$work = New-TestDir; $dir = New-TestDir
$s = Complete-Session (Start-Session $Exe $dir @('wait 1', 'play', 'pause', 'last 5', 'a', 'b', 'playab', 'live', 'step 1', 'pl play', 'pl next', 'pl stop', 'wait 0.5', 'report empty') $work)
Check 'pusty folder: polecenia bez plikow nic nie psuja' ($s.Reports.empty.PLAYER.state -eq 'empty' -and $s.Reports.empty.FILE.Count -eq 0)
$s = Complete-Session (Start-Session $Exe "$dir\nie-ma-takiego" @('wait 1', 'report missing') $work)
Check 'nieistniejacy folder: pusta lista' ($s.Reports.missing.FILE.Count -eq 0)
Remove-Item $dir, $work -Recurse -Force -ErrorAction SilentlyContinue
Remove-TestProfile
"Wynik: bledow $errors"
exit $errors
