# Wspolne dla skryptow testowych: uruchamianie programu z bibliotekami Qt i GStreamera oraz sprawdzenia.
$root = Split-Path $PSScriptRoot
$gstBin = "$env:LOCALAPPDATA\Programs\gstreamer\1.0\msvc_x86_64\bin"
$qtBin = Get-ChildItem C:\Qt -Directory -ErrorAction SilentlyContinue | ForEach-Object { Get-ChildItem $_.FullName -Directory -Filter 'msvc*_64' } |
    Sort-Object FullName | Select-Object -Last 1 | ForEach-Object { "$($_.FullName)\bin" }
$errors = 0
function Check([string]$what, [bool]$ok, [string]$got = '') { if ($ok) { "ok    $what  $got" } else { "BLAD  $what  $got"; $script:errors++ } }
# Program z build\ dostaje PATH z Qt i GStreamerem; paczka z dist\ ma wszystko obok siebie. $profileName = osobne ustawienia.
function Start-Player([string]$exe, [string[]]$arguments, [string]$stdout = '', [string]$profileName = 'test') {
    $saved = $env:PATH
    if ($exe -like '*\build\*') { $env:PATH = "$qtBin;$gstBin;$saved" }
    $env:ISOGP_PROFILE = $profileName
    $a = @{ FilePath = $exe; ArgumentList = $arguments; PassThru = $true }
    if ($stdout) { $a.RedirectStandardOutput = $stdout }
    $p = Start-Process @a
    $null = $p.Handle       # bez tego ExitCode bywa pusty
    $env:PATH = $saved
    $env:ISOGP_PROFILE = $null
    $p
}
