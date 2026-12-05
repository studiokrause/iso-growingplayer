# Wszystkie testy po kolei (przed wydaniem - na paczce: -Exe dist\IsoGrowingPlayer\IsoGrowingPlayer.exe).
# Wymaga ffmpeg / ffprobe w PATH, zbudowanego ISO Recordera i NDI Runtime.
param([string]$Exe = '', [string]$Recorder = 'D:\opencode\iso recorder\build\IsoRecorder.exe')
$ErrorActionPreference = 'Continue'
$root = Split-Path $PSScriptRoot
if (-not $Exe) { $Exe = "$root\build\IsoGrowingPlayer.exe" }
$Exe = (Resolve-Path -LiteralPath $Exe).Path
$total = 0
function Step([string]$name, [scriptblock]$run) { "=== $name"; & $run; $script:total += $LASTEXITCODE; $global:LASTEXITCODE = 0 }
Step 'growing' { & "$PSScriptRoot\growing_test.ps1" -Exe $Exe -Recorder $Recorder -Only mp4:h264,mov:h264,mov:h265,mov:prores,mp4:av1,mkv:h264,mkv:h265,mkv:av1,mkv:prores,ts:h264,ts:h265 }
foreach ($c in 'mp4', 'mkv', 'ts') { Step "live $c" { & "$PSScriptRoot\live_test.ps1" -Exe $Exe -Recorder $Recorder -Container $c } }
Step 'app' { & "$PSScriptRoot\app_test.ps1" -Exe $Exe -Recorder $Recorder }
Step 'ui' { & "$PSScriptRoot\ui_test.ps1" -Exe $Exe -Recorder $Recorder }
Step 'recmarker' { & "$PSScriptRoot/recmarker_test.ps1" -Exe $Exe -Recorder $Recorder }
Step 'robust' { & "$PSScriptRoot\robust_test.ps1" -Exe $Exe -Recorder $Recorder }
Step 'remote' { & "$PSScriptRoot\remote_test.ps1" -Exe $Exe -Recorder $Recorder }
Step 'companion' { & "$PSScriptRoot\companion_test.ps1" -Exe $Exe }
Step 'ndi' { & "$PSScriptRoot\ndi_test.ps1" -Exe $Exe -Recorder $Recorder }
Step 'perf' { & "$PSScriptRoot\perf_test.ps1" -Exe $Exe -Recorder $Recorder }
"=== RAZEM bledow: $total"
exit $total
