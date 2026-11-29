# Uruchomienie programu ze skryptem polecen i odczyt raportow (uzywane przez testy funkcji).
. "$PSScriptRoot\common.ps1"
. "$PSScriptRoot\recorder.ps1"
$inv = [cultureinfo]::InvariantCulture

function Start-Session([string]$exe, [string]$folder, [string[]]$commands, [string]$work, [string[]]$extra = @(), [string]$profileName = 'apptest') {
    # czysty profil: ustawienia i playlista nie przechodza miedzy testami
    Remove-Item "HKCU:\Software\StudioKrause\IsoGrowingPlayer-$profileName" -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item "$env:LOCALAPPDATA\IsoGrowingPlayer-$profileName" -Recurse -Force -ErrorAction SilentlyContinue
    $script = Join-Path $work "script_$(Get-Random).txt"
    [IO.File]::WriteAllLines($script, $commands)
    $out = "$script.out"
    $p = Start-Player $exe (@('--folder', "`"$folder`"", '--mute', '--lang', 'en', '--script', "`"$script`"") + $extra) $out $profileName
    [pscustomobject]@{ Process = $p; Out = $out; Profile = $profileName }
}

function Complete-Session($s, [int]$limit = 300) {
    if (-not $s.Process.WaitForExit($limit * 1000)) { $s.Process.Kill(); Check 'program zakonczyl skrypt w czasie' $false }
    $lines = Get-Content $s.Out -Encoding utf8
    $reports = @{}
    $current = $null
    foreach ($l in $lines) {
        if ($l -match '^--- report (.+)$') { $current = @{ FILE = @(); CLIP = @() }; $reports[$Matches[1].Trim()] = $current; continue }
        if (-not $current) { continue }
        if ($l -match '^(PLAYER|PL) (.+)$') {
            $name = $Matches[1]; $h = @{}
            foreach ($m in [regex]::Matches($Matches[2], '(\w+)=(\S*)')) { $h[$m.Groups[1].Value] = $m.Groups[2].Value }
            if ($Matches[0] -match 'file=(.*)$') { $h['file'] = $Matches[1] }
            $current[$name] = [pscustomobject]$h
        } elseif ($l -match '^FILE (\S+) status=(\w+) dur=(\S+) start=(\S+) note="(.*)"') {
            $current.FILE += [pscustomobject]@{ name = $Matches[1]; status = $Matches[2]; dur = [double]::Parse($Matches[3], $inv); start = $Matches[4]; note = $Matches[5] }
        } elseif ($l -match '^CLIP (\d+) (\S+) in=(\S+) out=(\S+) speed=(\S+) time=(\S*) file=(.*)$') {
            $current.CLIP += [pscustomobject]@{ n = [int]$Matches[1]; name = $Matches[2]; in = [double]::Parse($Matches[3], $inv)
                out = [double]::Parse($Matches[4], $inv); speed = [double]::Parse($Matches[5], $inv); time = $Matches[6]; file = $Matches[7] }
        } elseif ($l -match '^AB a=(\S+) b=(\S+)') {
            $current.AB = [pscustomobject]@{ a = [double]::Parse($Matches[1], $inv); b = [double]::Parse($Matches[2], $inv) }
        } elseif ($l -match '^MESSAGE (.*)$') { $current.MESSAGE = $Matches[1] }
    }
    $s | Add-Member -NotePropertyName Reports -NotePropertyValue $reports -Force
    $s | Add-Member -NotePropertyName Lines -NotePropertyValue $lines -Force
    Check 'skrypt wykonany bez bledow' (($lines -contains 'script done errors=0')) ''
    $lines | Where-Object { $_ -match '^SCRIPT ERROR' }
    $s
}

function Num($v) { [double]::Parse("$v", $inv) }
function Near([double]$a, [double]$b, [double]$tolerance = 0.001) { [Math]::Abs($a - $b) -le $tolerance }
function Remove-TestProfile([string]$profileName = 'apptest') {
    Remove-Item "HKCU:\Software\StudioKrause\IsoGrowingPlayer-$profileName" -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item "$env:LOCALAPPDATA\IsoGrowingPlayer-$profileName" -Recurse -Force -ErrorAction SilentlyContinue
}
