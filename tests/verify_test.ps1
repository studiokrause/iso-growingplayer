# Porownanie czytnikow i dekoderow programu z ffmpeg: te same klatki (MD5 surowego obrazu) w tej samej liczbie,
# do tego dostep swobodny (skoki, krok wstecz) i obecnosc dzwieku.
# Uzycie:  tests\verify_test.ps1 -Files a.mp4,b.mkv [-Exe sciezka]     (wymaga ffmpeg w PATH)
param([Parameter(Mandatory)][string[]]$Files, [string]$Exe = '')
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\common.ps1"
if (-not $Exe) { $Exe = "$root\build\IsoGrowingPlayer.exe" }
foreach ($file in $Files) {
    $path = (Resolve-Path -LiteralPath $file).Path
    $out = Join-Path $env:TEMP "isogp_verify_$(Get-Random).txt"
    $p = Start-Player $Exe @('--verify', "`"$path`"") $out
    if (-not $p.WaitForExit(600000)) { $p.Kill(); Check "$path - przekroczony czas" $false; continue }
    $lines = Get-Content $out
    $mine = @($lines | Where-Object { $_ -match '^\d+ -?\d+ [0-9a-f]{32}' } | ForEach-Object { ($_ -split ' ')[2] })
    $ref = @(cmd /c "ffmpeg -v error -i `"$path`" -map 0:v:0 -fps_mode passthrough -f framemd5 - 2>nul" | Where-Object { $_ -notmatch '^#' } |
        ForEach-Object { ($_ -split ',')[-1].Trim() })
    $diff = 0
    for ($i = 0; $i -lt [Math]::Max($mine.Count, $ref.Count); $i++) { if ($mine[$i] -ne $ref[$i]) { $diff++ } }
    $summary = ($lines | Where-Object { $_ -match '^(index|decoded|random|audio|errors)' }) -join ' | '
    Check ("{0}: {1} klatek jak ffmpeg ({2}), roznic {3}" -f (Split-Path $path -Leaf), $mine.Count, $ref.Count, $diff) `
        ($mine.Count -gt 0 -and $diff -eq 0 -and ($lines -contains 'errors=0'))
    "      $summary"
    $lines | Where-Object { $_ -match '^error' } | Select-Object -First 5
    Remove-Item $out
}
"Wynik: bledow $errors"
exit $errors
