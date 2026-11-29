# Modul Bitfocus Companion: testy jednostkowe modulu i sprawdzenie od konca do konca - prawdziwy program z wlaczonym OSC
# steruje sie tym samym kodem, ktorego uzywa Companion. Wymaga Node.js i bibliotek modulu (npm install w companion\isogrowingplayer).
# Uzycie:  tests\companion_test.ps1 [-Exe ..] [-Port 18102]
param([string]$Exe = '', [int]$Port = 18102, [string]$Recorder = '')
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\session.ps1"
if (-not $Exe) { $Exe = "$root\build\IsoGrowingPlayer.exe" }
$module = "$root\companion\isogrowingplayer"
$dir = New-TestDir
ffmpeg -v error -y -f lavfi -i 'testsrc2=s=640x360:r=25:d=30' -c:v libx264 -preset ultrafast -g 25 -pix_fmt yuv420p (Join-Path $dir 'mecz.mp4')
(Get-Item (Join-Path $dir 'mecz.mp4')).LastWriteTime = (Get-Date).AddMinutes(-5)

'--- testy modulu'
Push-Location $module
node --test test/module.test.js 2>&1 | Select-String -Pattern '^. (tests|pass|fail) |^✖'
Check 'testy jednostkowe modulu' ($LASTEXITCODE -eq 0)
Pop-Location

'--- od konca do konca'
Remove-TestProfile 'companion'
$key = 'HKCU:\Software\StudioKrause\IsoGrowingPlayer-companion\remote'
New-Item $key -Force | Out-Null
Set-ItemProperty $key osc 'true'; Set-ItemProperty $key oscPort $Port
$script = Join-Path $dir 'wait.txt'
[IO.File]::WriteAllLines($script, [string[]]@('wait 75', 'report end'))
$p = Start-Player $Exe @('--folder', "`"$dir`"", '--mute', '--lang', 'en', '--script', "`"$script`"") "$script.out" 'companion'
Start-Sleep 3
Push-Location $module
node test/e2e.mjs $Port
Check 'modul steruje programem i odbiera stan' ($LASTEXITCODE -eq 0) "(bledow $LASTEXITCODE)"
Pop-Location
if (-not $p.WaitForExit(90000)) { $p.Kill() }
Remove-TestProfile 'companion'
Remove-Item $dir -Recurse -Force -ErrorAction SilentlyContinue
"Wynik: bledow $errors"
exit $errors
