# Czytnik na pliku, ktory naprawde rosnie: ISO Recorder nagrywa, program sledzi plik (--follow), dekodujac przez caly
# czas klatke odlegla o bufor od konca. Warunki: dlugosc tylko rosnie, klatki daja sie odczytac, po zakonczeniu
# indeks sledzony = indeks zbudowany od zera = ffmpeg, a klatki odczytane w trakcie sa identyczne jak w gotowym pliku.
# Uzycie:  tests\growing_test.ps1 [-Exe ..] [-Recorder ..] [-Seconds 20] [-Only mp4:h264,mkv:h264]   (wymaga ffmpeg w PATH)
param([string]$Exe = '', [string]$Recorder = 'D:\opencode\iso recorder\build\IsoRecorder.exe', [int]$Seconds = 20,
      [string[]]$Only = @('mp4:h264', 'mov:h265', 'mov:prores', 'mp4:av1', 'mkv:h264', 'ts:h264', 'ts:h265'),
      [double]$Buffer = 2.0, [string[]]$Extra = @())
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\common.ps1"
. "$PSScriptRoot\recorder.ps1"
if (-not $Exe) { $Exe = "$root\build\IsoGrowingPlayer.exe" }
foreach ($case in $Only) {
    $container, $codec = $case -split ':'
    $dir = New-TestDir
    $rec = Start-Recorder $Recorder $dir (@('--container', $container, '--codec', $codec, '--rec-delay', 3, '--rec-test', $Seconds) + $Extra)
    $file = Wait-Recording $dir $container
    if (-not $file) { Check "$case - nagranie nie powstalo" $false; Stop-Recorder $rec; continue }
    $out = "$dir\follow.txt"
    $p = Start-Player $Exe @('--follow', "`"$($file.FullName)`"", '--seconds', ($Seconds + 6), '--interval', 500, '--buffer', $Buffer) $out
    if (-not $p.WaitForExit(($Seconds + 90) * 1000)) { $p.Kill() }
    Stop-Recorder $rec
    $lines = Get-Content $out
    $live = @($lines | Where-Object { $_ -match '^t=' })
    $grow = @($live | ForEach-Object { if ($_ -match 'duration=([\d.]+)') { [double]::Parse($Matches[1], [cultureinfo]::InvariantCulture) } })
    $distinct = @($grow | Where-Object { $_ -gt 0 -and $_ -lt $Seconds - 1.5 } | Sort-Object -Unique)
    $firstAt = ($live | Where-Object { $_ -match 'frame=' } | Select-Object -First 1) -replace '^t=([\d.]+).*', '$1'
    $maxDecode = ($live | ForEach-Object { if ($_ -match 'decode=(\d+)ms') { [int]$Matches[1] } } | Measure-Object -Maximum).Maximum
    $final = ($lines | Where-Object { $_ -match '^final' }) -replace '^final ', ''
    $errLine = $lines | Where-Object { $_ -match '^decoded=' }
    # porownanie z ffmpeg: liczba klatek i sumy kontrolne klatek odczytanych w trakcie
    $ref = @(cmd /c "ffmpeg -v error -i `"$($file.FullName)`" -map 0:v:0 -fps_mode passthrough -f framemd5 - 2>nul" | Where-Object { $_ -notmatch '^#' } |
        ForEach-Object { ($_ -split ',')[-1].Trim() })
    $bad = 0; $checked = 0
    foreach ($l in $live) { if ($l -match 'frame=(\d+) .*md5=([0-9a-f]{32})') { $checked++; if ($ref[[int]$Matches[1]] -ne $Matches[2]) { $bad++ } } }
    $jumpBad = 0; $jumps2 = 0
    foreach ($l in $lines) { if ($l -match '^rnd frame=(\d+) md5=([0-9a-f]{32})') { $jumps2++; if ($ref[[int]$Matches[1]] -ne $Matches[2]) { $jumpBad++ } } }
    $followed = if ($final -match 'followed=(\d+)') { [int]$Matches[1] } else { -1 }
    # odstep miedzy kolejnymi przyrostami dostepnej dlugosci
    $jumps = for ($i = 1; $i -lt $distinct.Count; $i++) { $distinct[$i] - $distinct[$i - 1] }
    $maxJump = ($jumps | Measure-Object -Maximum).Maximum
    Check ("{0,-10} rosnie w trakcie: {1} roznych dlugosci, najwiekszy skok {2:N1} s" -f $case, $distinct.Count, $maxJump) ($distinct.Count -ge [Math]::Min(8, $Seconds / 3))
    Check ("{0,-10} klatki w trakcie: {1} sprawdzonych, zlych {2}, pierwsza po {3} s, najdluzsze dekodowanie {4} ms" -f $case, $checked, $bad, $firstAt, $maxDecode) ($checked -ge 8 -and $bad -eq 0)
    Check ("{0,-10} skoki w trakcie nagrywania: {1} klatek sprawdzonych, zlych {2}" -f $case, $jumps2, $jumpBad) ($jumps2 -ge 20 -and $jumpBad -eq 0)
    Check ("{0,-10} po zakonczeniu: {1}; ffmpeg {2}" -f $case, $final, $ref.Count) ($followed -eq $ref.Count -and $errLine -match 'errors=0')
    if ($errLine -notmatch 'errors=0') { $live | Where-Object { $_ -match 'SHORTER|NOFRAME' } | Select-Object -First 5 }
    if ($env:ISOGP_KEEP) { "      pliki: $dir" } else { Remove-Item $dir -Recurse -Force -ErrorAction SilentlyContinue }
}
"Wynik: bledow $errors"
exit $errors
