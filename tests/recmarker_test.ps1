# Markery postawione w ISO Recorderze (3.9+): skoki miedzy nimi, dodanie do playlisty i marker przez granice czesci.
# Uzycie:  tests\recmarker_test.ps1 [-Exe ..] [-Recorder ..]
param([string]$Exe = '', [string]$Recorder = 'D:\opencode\iso recorder\build\IsoRecorder.exe')
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\session.ps1"
if (-not $Exe) { $Exe = "$root\build\IsoGrowingPlayer.exe" }
$dir = New-TestDir
$work = New-TestDir

# 24 s nagrania, marker co 5 s (ok. 1, 6, 11, 16, 21 s), podzial co 11 s
$rec = Start-Recorder $Recorder $dir @('--container', 'mkv', '--rec-test', 24, '--marker-every', 5, '--split-every', 11)
Stop-Recorder $rec 90
$j = Get-Content (Get-ChildItem $dir -Filter *.json | Select-Object -First 1).FullName -Raw -Encoding utf8 | ConvertFrom-Json
Check 'nagranie ma markery i co najmniej dwie czesci' (@($j.markers).Count -ge 4 -and $j.parts.Count -ge 2) "($(@($j.markers).Count) markerow, $($j.parts.Count) czesci)"
$part2 = $j.parts[1].startMs / 1000
$inPart2 = @($j.markers | Where-Object { $_.atMs / 1000 -ge $part2 -and ($_.atMs / 1000 - $part2) -lt 7 })[0]
$rel = $inPart2.atMs / 1000 - $part2

$s = Start-Session $Exe $dir @(
    'wait 4', 'open _002', 'wait 2', 'pause', 'seek 0', 'wait 1',
    'recmarker next', 'wait 1', 'report first',
    'recmarker next', 'wait 1', 'report second',
    'recmarker prev', 'wait 1', 'report back',
    'recmarker add', 'wait 1', 'report added',
    'quit') $work
$s = Complete-Session $s 90
$first = Num $s.Reports.first.PLAYER.pos
$second = Num $s.Reports.second.PLAYER.pos
$back = Num $s.Reports.back.PLAYER.pos
Check 'skok do nastepnego markera' (Near $first $rel 0.1) "(pozycja $first, marker $rel)"
Check 'drugi skok idzie dalej' ($second -gt $first + 3) "($second)"
Check 'skok do poprzedniego wraca' (Near $back $first 0.1) "($back)"
# nazwy markerow maja spacje, wiec wiersze CLIP czytane sa tutaj
$clips = @(foreach ($l in $s.Lines) {
    if ($l -match '^CLIP .* in=(\S+) out=(\S+) .*file=(.*)$') { [pscustomobject]@{ in = Num $Matches[1]; out = Num $Matches[2]; file = $Matches[3] } }
})
# marker blizej niz 8 s od poczatku czesci 2: dwie pozycje (koniec czesci 1 i poczatek czesci 2)
$total = ($clips | ForEach-Object { $_.out - $_.in } | Measure-Object -Sum).Sum
Check 'marker przez granice czesci: dwie pozycje playlisty' ($clips.Count -eq 2 -and $clips[0].file -match '_001' -and $clips[1].file -match '_002' -and $clips[1].in -eq 0) `
    "($(($clips | ForEach-Object { '{0} {1}-{2}' -f $_.file, $_.in, $_.out }) -join '; '))"
Check 'laczna dlugosc 8 s przed i 2 s po' (Near $total 10 0.2) "($total s)"

Remove-TestProfile
Remove-Item $dir, $work -Recurse -Force -ErrorAction SilentlyContinue
"Wynik: bledow $errors"
exit $errors
