# Uruchamianie ISO Recordera jako zrodla naprawde rosnacych plikow (osobny profil - ustawienia wlasciciela nietkniete).
function New-TestDir { $d = Join-Path $env:TEMP "isogp_$(Get-Random)"; New-Item -ItemType Directory $d | Out-Null; $d }
function Start-Recorder([string]$exe, [string]$dir, [string[]]$extra, [int]$channels = 1) {
    if (-not (Test-Path $exe)) { throw "Brak ISO Recordera: $exe (podaj -Recorder)" }
    $saved = $env:PATH
    if ($exe -like '*\build\*') { $env:PATH = "$qtBin;$gstBin;$saved" }
    $env:ISOREC_PROFILE = 'isogptest'
    $a = @('--demo', $channels, '--lang', 'en', '--out', "`"$dir`"", '--dump-log', "`"$dir\recorder.log`"") + $extra
    if ($extra -contains 'mp4' -or $extra -contains 'mov') { $a += '--growing' }
    $p = Start-Process $exe -ArgumentList $a -PassThru
    $env:PATH = $saved
    $env:ISOREC_PROFILE = $null
    $p
}
function Wait-Recording([string]$dir, [string]$container, [int]$limit = 30) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($sw.Elapsed.TotalSeconds -lt $limit) {
        $f = Get-ChildItem $dir -Recurse -Filter "*.$container" -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($f) { return $f }
        Start-Sleep -Milliseconds 200
    }
}
# Czeka na samodzielne zakonczenie; zabija tylko proces uruchomiony przez test.
function Stop-Recorder($p, [int]$limit = 45) { if ($p -and -not $p.WaitForExit($limit * 1000)) { $p.Kill() } }
