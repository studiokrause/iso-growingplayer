# Zdalne sterowanie: OSC prawdziwymi pakietami UDP na rosnacym nagraniu (stan z informacji zwrotnej), staly cel
# informacji zwrotnej i ustawienia z rejestru, domyslnie wylaczone, zajety port, samokontrola (kodek OSC, mapa MIDI,
# MIDI learn, polecenia). Opcjonalnie -MidiDevice nazwa: otwarcie prawdziwego wejscia MIDI (nic do niego nie wysyla).
# Uzycie:  tests\remote_test.ps1 [-Exe ..] [-Recorder ..] [-Port 18101] [-MidiDevice nanoKONTROL2] [-Shots folder]
param([string]$Exe = '', [string]$Recorder = 'D:\opencode\iso recorder\build\IsoRecorder.exe', [int]$Port = 18101,
      [string]$MidiDevice = '', [string]$Shots = '')
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\session.ps1"
if (-not $Exe) { $Exe = "$root\build\IsoGrowingPlayer.exe" }

function Pad([System.Collections.Generic.List[byte]]$b) { while ($b.Count % 4) { $b.Add(0) } }
function OscStr([System.Collections.Generic.List[byte]]$b, [string]$s) { $b.AddRange([Text.Encoding]::UTF8.GetBytes($s)); $b.Add(0); Pad $b }
function OscMsg([string]$path, $arg = $null) {
    $b = New-Object 'System.Collections.Generic.List[byte]'
    OscStr $b $path
    if ($null -eq $arg) { OscStr $b ',' }
    elseif ($arg -is [int]) { OscStr $b ',i'; $b.AddRange([byte[]]([BitConverter]::GetBytes([int]$arg)[3..0])) }
    elseif ($arg -is [double]) { OscStr $b ',f'; $b.AddRange([byte[]]([BitConverter]::GetBytes([single]$arg)[3..0])) }
    else { OscStr $b ',s'; OscStr $b ([string]$arg) }
    , $b.ToArray()
}
function OscDecode([byte[]]$d) {
    $end = [Array]::IndexOf($d, [byte]0, 0); $path = [Text.Encoding]::UTF8.GetString($d, 0, $end); $i = ($end + 4) -band -4
    $end = [Array]::IndexOf($d, [byte]0, $i); $tags = [Text.Encoding]::UTF8.GetString($d, $i, $end - $i); $i = ($end + 4) -band -4
    $v = $null
    if ($tags -eq ',i') { $v = [BitConverter]::ToInt32([byte[]]@($d[$i + 3], $d[$i + 2], $d[$i + 1], $d[$i]), 0) }
    elseif ($tags -eq ',f') { $v = [BitConverter]::ToSingle([byte[]]@($d[$i + 3], $d[$i + 2], $d[$i + 1], $d[$i]), 0) }
    elseif ($tags -eq ',s') { $e = [Array]::IndexOf($d, [byte]0, $i); $v = [Text.Encoding]::UTF8.GetString($d, $i, $e - $i) }
    @{ path = $path; value = $v }
}
$udp = New-Object Net.Sockets.UdpClient 0
$udp.Client.ReceiveTimeout = 50
$udp.Client.ReceiveBufferSize = 4MB
$state = @{}
function Pump([int]$ms = 0) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    do {
        try { do { $ep = New-Object Net.IPEndPoint ([Net.IPAddress]::Any, 0); $m = OscDecode ($udp.Receive([ref]$ep)); $script:state[$m.path] = $m.value } while ($udp.Available -gt 0) } catch {}
    } while ($sw.ElapsedMilliseconds -lt $ms)
}
function Send([string]$path, $arg = $null) { $b = OscMsg "/isogp/$path" $arg; [void]$udp.Send($b, $b.Length, '127.0.0.1', $Port) }
function S([string]$path) { $state["/isogp/$path"] }
function WaitFor([string]$path, [scriptblock]$ok, [int]$sec = 10) {
    $t = [Diagnostics.Stopwatch]::StartNew(); $keep = 0
    while ($t.Elapsed.TotalSeconds -lt $sec) {
        Pump 100
        $v = S $path
        if ($null -ne $v -and (& $ok $v)) { return $true }
        if ($t.Elapsed.TotalSeconds -gt $keep) { Send 'status'; $keep += 3 }
    }
    $false
}
function Start-Remote([string]$folder, [string[]]$extra, [string]$profileName) {
    $a = @('--folder', "`"$folder`"", '--mute') + $extra
    Start-Player $Exe $a '' $profileName
}
function Stop-Mine($p) { if ($p -and -not $p.HasExited) { $null = $p.CloseMainWindow(); if (-not $p.WaitForExit(8000)) { $p.Kill() } } }

'--- A. samokontrola: kodek OSC, mapa MIDI, MIDI learn, polecenia'
$dir = New-TestDir
Remove-TestProfile 'remotetest'
$rec = Start-Recorder $Recorder $dir @('--container', 'mp4', '--rec-delay', 3, '--rec-test', 14) 2
Stop-Recorder $rec 60
$p = Start-Player $Exe @('--folder', "`"$dir`"", '--mute', '--remote-selftest') "$dir\self.txt" 'remotetest'
if (-not $p.WaitForExit(120000)) { $p.Kill() }
$self = Get-Content "$dir\self.txt" -Encoding utf8
Check 'samokontrola programu' ($p.ExitCode -eq 0 -and @($self | Where-Object { $_ -match '^ok ' }).Count -ge 40) ("({0} sprawdzen) {1}" -f @($self | Where-Object { $_ -match '^(ok|BLAD)' }).Count, (($self | Where-Object { $_ -match '^BLAD' }) -join '; '))
Remove-Item $dir -Recurse -Force -ErrorAction SilentlyContinue

'--- B. OSC na rosnacym nagraniu'
$dir = New-TestDir
Remove-TestProfile 'remotetest'
$app = Start-Remote $dir @('--osc-port', $Port) 'remotetest'
$rec = $null
try {
    Check 'odpowiedz na /isogp/status: wersja i pusta lista' ((WaitFor 'version' { $true } 15) -and (S 'files') -eq 0 -and (S 'player/state') -eq 'EMPTY' -and (S 'file/1/status') -eq 'NONE') "(wersja $(S 'version'))"
    $rec = Start-Recorder $Recorder $dir @('--container', 'mp4', '--rec-delay', 3, '--rec-test', 40) 2
    Check 'lista: nowy plik z opisem bufora' (WaitFor 'file/1/status' { param($v) $v -eq 'BUFFER' } 20) "($(S 'file/1/channel'), $(S 'file/1/seconds') s)"
    Check 'lista: potem GROWING, dlugosc rosnie' ((WaitFor 'file/1/status' { param($v) $v -eq 'GROWING' } 20) -and (WaitFor 'file/1/seconds' { param($v) $v -ge 6 } 20)) "($(S 'file/1/duration'), start $(S 'file/1/start'))"
    Send 'file/1/live'
    Check 'file/1/live: odtwarza przy koncu' ((WaitFor 'player/live' { param($v) $v -eq 1 }) -and (S 'player/filenumber') -eq 1 -and (S 'player/channel') -match 'TEST') "($(S 'player/state'), bufor $(S 'player/buffer'))"
    Check 'czas zegarowy i pozycja' ((S 'player/time') -match '^\d\d:\d\d:\d\d$' -and (S 'player/position') -match '^\d\d:\d\d:\d\d:\d\d$')
    Send 'player/pause'
    Check 'pause' (WaitFor 'player/state' { param($v) $v -eq 'PAUSED' })
    Send 'player/seek' 2.0
    Check 'seek 2.0 (float)' (WaitFor 'player/seconds' { param($v) [Math]::Abs($v - 2.0) -lt 0.01 }) "($(S 'player/seconds'))"
    Send 'player/a'; Pump 200; Send 'player/jump' 2; Pump 300; Send 'player/b'; Pump 200; Send 'player/ab/add'
    Check 'A, jump, B, dodaj do playlisty' ((WaitFor 'playlist/count' { param($v) $v -eq 1 }) -and (WaitFor 'playlist/1/length' { param($v) [Math]::Abs($v - 2.04) -lt 0.01 }) -and (S 'player/a') -eq 1) "($(S 'playlist/1/name') $(S 'playlist/1/length') s)"
    Send 'player/seek' 5.0; Pump 300; Send 'player/mark/3'; Pump 100; Send 'player/mark' 1.5
    Check 'mark/3 i mark 1.5' ((WaitFor 'playlist/count' { param($v) $v -eq 3 }) -and (S 'playlist/2/length') -eq 3 -and (S 'playlist/3/length') -eq 1.5)
    Send 'player/speed' 50
    Check 'speed 50 (int)' (WaitFor 'player/speed' { param($v) $v -eq 50 })
    Send 'player/speed/200'
    Check 'speed/200' (WaitFor 'player/speed' { param($v) $v -eq 200 })
    Send 'player/speed' 0.0
    Check 'speed 0.0 = stop' (WaitFor 'player/speed' { param($v) $v -eq 0 })
    Send 'player/speed/100'; Pump 100; Send 'player/toggle'
    Check 'toggle: gra' (WaitFor 'player/playing' { param($v) $v -eq 1 })
    Send 'player/toggle' 0
    Pump 500
    Check 'argument 0 (zwolnienie przycisku) ignorowany' ((S 'player/playing') -eq 1)
    Send 'playlist/cue/1'
    Check 'playlist/cue/1' ((WaitFor 'playlist/current' { param($v) $v -eq 1 }) -and (WaitFor 'playlist/state' { param($v) $v -eq 'PAUSED' }))
    Send 'playlist/play'
    Check 'playlist/play, auto next przechodzi do 2' ((WaitFor 'playlist/playing' { param($v) $v -eq 1 }) -and (WaitFor 'playlist/current' { param($v) $v -eq 2 } 8))
    Send 'playlist/stop'; Send 'playlist/select' 3; Send 'playlist/selected/speed' 50
    Check 'wybor markera i jego predkosc' ((WaitFor 'playlist/selected' { param($v) $v -eq 3 }) -and (WaitFor 'playlist/3/speed' { param($v) $v -eq 50 }))
    Send 'playlist/loop/on'; Send 'player/from/live'
    Check 'petla listy i "od konca live"' ((WaitFor 'playlist/loop' { param($v) $v -eq 1 }) -and (WaitFor 'player/from' { param($v) $v -eq 'live' }))
    Send 'ndi/player/on'
    Check 'NDI wlacz' (WaitFor 'player/ndi' { param($v) $v -eq 1 })
    Send 'ndi/player' 0
    Check 'NDI wylacz argumentem 0' (WaitFor 'player/ndi' { param($v) $v -eq 0 })
    Send 'file/2'
    Check 'file/2: drugi kanal' (WaitFor 'player/filenumber' { param($v) $v -eq 2 }) "($(S 'player/file'))"
    Send 'file/previous'
    Check 'file/previous' (WaitFor 'player/filenumber' { param($v) $v -eq 1 })
    # pakiet #bundle z dwoma komunikatami
    $b = New-Object 'System.Collections.Generic.List[byte]'
    $b.AddRange([Text.Encoding]::ASCII.GetBytes('#bundle')); $b.Add(0); $b.AddRange((New-Object byte[] 8))
    foreach ($m in @((OscMsg '/isogp/player/pause'), (OscMsg '/isogp/player/speed/25'))) { $b.AddRange([byte[]]([BitConverter]::GetBytes([int]$m.Length)[3..0])); $b.AddRange($m) }
    [void]$udp.Send($b.ToArray(), $b.Count, '127.0.0.1', $Port)
    Check 'pakiet #bundle' ((WaitFor 'player/speed' { param($v) $v -eq 25 }) -and (WaitFor 'player/state' { param($v) $v -eq 'PAUSED' }))
    [void]$udp.Send([byte[]](1, 2, 3), 3, '127.0.0.1', $Port); Send 'nie/ma' ; Send 'player/speed' 'abc'; Send 'playlist/cue/99'; Send 'player/live'
    Check 'smieci i nieznane sciezki nic nie psuja' ((WaitFor 'player/live' { param($v) $v -eq 1 }) -and -not $app.HasExited)
} finally {
    Stop-Mine $app
    if ($rec -and -not $rec.HasExited) { $rec.Kill() }
}

'--- C. domyslnie wylaczone; ustawienia z rejestru; staly cel informacji zwrotnej; zajety port'
Remove-TestProfile 'remotetest'
$app = Start-Remote $dir @() 'remotetest'
Start-Sleep 5
$ports = @(Get-NetUDPEndpoint -OwningProcess $app.Id -ErrorAction SilentlyContinue | Where-Object { $_.LocalPort -in 8000, 8100, 9100, $Port })
Check 'bez wlaczenia program nie otwiera portu OSC' ($ports.Count -eq 0) "($(($ports.LocalPort) -join ', '))"
Stop-Mine $app
$listener = New-Object Net.Sockets.UdpClient ($Port + 1)
$listener.Client.ReceiveTimeout = 200
$key = 'HKCU:\Software\StudioKrause\IsoGrowingPlayer-remotetest\remote'
New-Item $key -Force | Out-Null
Set-ItemProperty $key osc 'true'; Set-ItemProperty $key oscPort $Port -Type DWord; Set-ItemProperty $key reply 'false'
Set-ItemProperty $key fbHost '127.0.0.1'; Set-ItemProperty $key fbPort ($Port + 1) -Type DWord
if ($MidiDevice) { Set-ItemProperty $key midi 'true'; Set-ItemProperty $key midiIn $MidiDevice }
$work = New-TestDir
$s = Start-Player $Exe @('--folder', "`"$dir`"", '--mute', '--script', "`"$work\s.txt`"") "$work\o.txt" 'remotetest'
[IO.File]::WriteAllLines("$work\s.txt", [string[]]@('wait 6', 'report remote', $(if ($Shots) { "remote $($Shots -replace '\\','/')/remote.png" } else { 'wait 0.1' })))
$got = @{}; $sw = [Diagnostics.Stopwatch]::StartNew()
while ($sw.Elapsed.TotalSeconds -lt 8) { try { $ep = New-Object Net.IPEndPoint ([Net.IPAddress]::Any, 0); $m = OscDecode ($listener.Receive([ref]$ep)); $got[$m.path] = $m.value } catch {} }
if (-not $s.WaitForExit(30000)) { $s.Kill() }
$o = Get-Content "$work\o.txt" -Encoding utf8
Check 'ustawienia z rejestru: staly cel dostaje stan bez wysylania polecen' ($got['/isogp/version'] -ne $null -and $got['/isogp/files'] -ge 2) "($($got.Count) wartosci)"
$message = ($o | Where-Object { $_ -match '^MESSAGE' }) -join ' '
Check 'komunikat o zdalnym sterowaniu' ($message -match "Remote control: OSC :$Port" -and $message -notmatch 'cannot open') "($message)"
if ($MidiDevice) { Check "wejscie MIDI '$MidiDevice' otwarte (nic do niego nie wyslano)" ($message -match 'MIDI in') "($message)" }
$listener.Close()
$busy = New-Object Net.Sockets.UdpClient $Port
[IO.File]::WriteAllLines("$work\s.txt", [string[]]@('wait 2', 'report busy'))
$s = Start-Player $Exe @('--folder', "`"$dir`"", '--mute', '--script', "`"$work\s.txt`"") "$work\o2.txt" 'remotetest'
if (-not $s.WaitForExit(30000)) { $s.Kill() }
$message = (Get-Content "$work\o2.txt" -Encoding utf8 | Where-Object { $_ -match '^MESSAGE' }) -join ' '
Check 'zajety port: komunikat, program dziala' ($s.ExitCode -eq 0 -and $message -match "cannot listen on port $Port") "($message)"
$busy.Close(); $udp.Close()
Remove-TestProfile 'remotetest'
Remove-Item $dir, $work -Recurse -Force -ErrorAction SilentlyContinue
"Wynik: bledow $errors"
exit $errors
