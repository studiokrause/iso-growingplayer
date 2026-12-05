# Buduje program i sklada samodzielna paczke w dist\IsoGrowingPlayer\ (zastepuje poprzednia; kod wyjscia 2 = program
# dziala z poprzedniej paczki, nowa czeka w dist\IsoGrowingPlayer.new\), a obok przenosny ZIP.
# Paczka zawiera EXE, biblioteki Qt i caly GStreamer - uruchamia sie dwuklikiem, bez instalowania czegokolwiek
# (do wyjsc NDI potrzebne jest NDI Runtime).
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$final = "$root\dist\IsoGrowingPlayer"
$dist = "$root\dist\IsoGrowingPlayer.new"     # paczka powstaje obok i dopiero gotowa zastepuje poprzednia

& "$PSScriptRoot\build.ps1"
if ($LASTEXITCODE) { throw 'Budowanie nie powiodlo sie.' }

$qt = Get-ChildItem C:\Qt -Directory | ForEach-Object { Get-ChildItem $_.FullName -Directory -Filter 'msvc*_64' } |
    Sort-Object FullName | Select-Object -Last 1 -ExpandProperty FullName
$gst = $env:GSTREAMER_1_0_ROOT_MSVC_X86_64
if (-not $gst) { $gst = [Environment]::GetEnvironmentVariable('GSTREAMER_1_0_ROOT_MSVC_X86_64', 'Machine') }
if (-not $gst) { $gst = [Environment]::GetEnvironmentVariable('GSTREAMER_1_0_ROOT_MSVC_X86_64', 'User') }
if (-not $gst) { $gst = "$env:LOCALAPPDATA\Programs\gstreamer\1.0\msvc_x86_64" }
$gst = $gst.TrimEnd('\')
if (-not (Test-Path "$gst\bin\gstreamer-1.0-0.dll")) { throw "Nie znaleziono GStreamera w $gst" }

if (Test-Path $dist) { Remove-Item $dist -Recurse -Force }
New-Item -ItemType Directory -Force $dist, "$dist\gstreamer-1.0", "$dist\gio\modules" | Out-Null

Copy-Item "$root\build\IsoGrowingPlayer.exe" $dist
& "$qt\bin\windeployqt.exe" --release --no-translations --no-system-d3d-compiler --no-opengl-sw --no-compiler-runtime "$dist\IsoGrowingPlayer.exe" | Out-Null
if ($LASTEXITCODE) { throw 'windeployqt nie powiodl sie.' }

# Biblioteki Visual C++ obok programu: na komputerze ze starszym pakietem program konczyl sie zaraz po ekranie powitalnym.
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$crt = Get-ChildItem "$vs\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT" -Directory | Sort-Object FullName | Select-Object -Last 1
if (-not $crt) { throw 'Nie znaleziono bibliotek Visual C++ (VC\Redist) w instalacji Visual Studio.' }
Copy-Item "$($crt.FullName)\*.dll" $dist

Copy-Item "$gst\bin\*.dll" $dist
Copy-Item "$gst\lib\gstreamer-1.0\*.dll" "$dist\gstreamer-1.0"
$scanner = Get-ChildItem $gst -Recurse -Filter 'gst-plugin-scanner.exe' | Select-Object -First 1
if ($scanner) { Copy-Item $scanner.FullName $dist }
if (Test-Path "$gst\lib\gio\modules") { Copy-Item "$gst\lib\gio\modules\*.dll" "$dist\gio\modules" }

# Paczka ma zawierac tylko skladniki na licencjach LGPL / BSD / MIT / MPL. Wtyczki GPL z instalacji GStreamera nie sa
# programowi potrzebne, wiec nie trafiaja do paczki.
$gpl = 'gsta52dec.dll', 'gstdtsdec.dll', 'gstdvdread.dll', 'gstresindvd.dll', 'gstx264.dll', 'gstx265.dll'
foreach ($f in $gpl) { Remove-Item "$dist\gstreamer-1.0\$f" -ErrorAction SilentlyContinue }
foreach ($f in 'x264-*.dll', 'x265.dll', 'dca-*.dll', 'dvdread-*.dll', 'dvdnav-*.dll', 'a52-*.dll') { Remove-Item "$dist\$f" -ErrorAction SilentlyContinue }
# windeployqt kopiuje systemowy ICU (od Windows 10 1903 jest w systemie) - nie rozprowadzamy plikow Windows
Remove-Item "$dist\icuuc.dll" -ErrorAction SilentlyContinue

# Kontrola po wszystkich kopiach: GStreamer nie moze nadpisac bibliotek C++ starszymi.
foreach ($f in 'msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll') {
    if ((Get-Item "$dist\$f").VersionInfo.FileVersion -ne (Get-Item "$($crt.FullName)\$f").VersionInfo.FileVersion) { throw "Zla wersja $f w paczce" }
}

Copy-Item "$root\LICENSE" "$dist\LICENSE.txt"

# Licencje bibliotek (THIRD-PARTY-NOTICES.md): teksty LGPL/GPL 3.0 i spis skladnikow Qt, pliki licencji z instalacji
# GStreamera bez skladnikow, ktorych nie ma w paczce (GPL) i bez licencji narzedzi (podfoldery "bins").
Copy-Item "$root\THIRD-PARTY-NOTICES.md" $dist
New-Item -ItemType Directory -Force "$dist\licenses\qt", "$dist\licenses\gstreamer" | Out-Null
Copy-Item "$root\licenses\*.txt" "$dist\licenses"
Copy-Item "$root\licenses\*.txt" "$dist\licenses\qt"
foreach ($m in 'qtbase', 'qtsvg') { Copy-Item (Get-ChildItem "$qt\sbom" -Filter "$m-*.spdx" | Where-Object Name -notlike '*source*').FullName "$dist\licenses\qt" }
$skip = 'x264', 'x265', 'a52dec', 'libdca', 'libdvdnav', 'libdvdread', 'pkg-config'
foreach ($d in Get-ChildItem "$gst\share\licenses" -Directory | Where-Object Name -notin $skip) {
    $files = @(Get-ChildItem $d.FullName -File)
    if (-not $files.Count) { continue }
    New-Item -ItemType Directory -Force "$dist\licenses\gstreamer\$($d.Name)" | Out-Null
    Copy-Item $files.FullName "$dist\licenses\gstreamer\$($d.Name)"
}
Copy-Item "$gst\share\versions.txt" "$dist\licenses\gstreamer"
foreach ($need in 'qt\LGPL-3.0.txt', 'gstreamer\ffmpeg', 'gstreamer\gstreamer-1.0', 'gstreamer\dav1d') {
    if (-not (Test-Path "$dist\licenses\$need")) { throw "Brak licencji w paczce: $need" }
}

# dokumentacja zdalnego sterowania (OSC, MIDI)
New-Item -ItemType Directory -Force "$dist\docs" | Out-Null
Copy-Item "$root\docs\Remote-Control.md", "$root\docs\User-Guide.md" "$dist\docs"

$version = (Select-String -Path "$root\CMakeLists.txt" -Pattern 'APP_VERSION_SHORT "([^"]+)"').Matches[0].Groups[1].Value

# Modul Bitfocus Companion (Stream Deck): druga paczka wydania (dist\*.tgz) i kopia w folderze programu. Wymaga Node.js;
# biblioteki modulu: npm ci w companion\isogrowingplayer. Wersja modulu musi odpowiadac wersji programu.
$module = "$root\companion\isogrowingplayer"
$tgz = "isogrowingplayer-$version.0.tgz"
Push-Location $module
if (-not (Test-Path 'node_modules')) { & npm.cmd ci | Out-Null; if ($LASTEXITCODE) { Pop-Location; throw 'npm ci nie powiodl sie.' } }
Remove-Item 'isogrowingplayer-*.tgz' -ErrorAction SilentlyContinue
& npm.cmd run package | Out-Null
$code = $LASTEXITCODE
Pop-Location
if ($code -or -not (Test-Path "$module\$tgz")) { throw "Nie powstal modul Companion $tgz - sprawdz wersje w companion\isogrowingplayer (package.json i manifest.json)." }
New-Item -ItemType Directory -Force "$dist\companion" | Out-Null
Copy-Item "$module\$tgz" "$dist\companion"
Remove-Item "$root\dist\isogrowingplayer-*.tgz" -ErrorAction SilentlyContinue
Copy-Item "$module\$tgz" "$root\dist"
Set-Content "$dist\VERSION.txt" "ISO GrowingPlayer $version`r`nBuilt: $(Get-Date -Format 'yyyy-MM-dd HH:mm')" -Encoding utf8
$size = (Get-ChildItem $dist -Recurse -File | Measure-Object Length -Sum).Sum

# Podmiana poprzedniej paczki. Gdy program z niej wlasnie dziala, niczego nie ruszamy - nowa paczka zostaje obok.
$running = @(Get-Process IsoGrowingPlayer -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$final\", [StringComparison]::OrdinalIgnoreCase) })
if ($running.Count) {
    "Paczka: $dist  (wersja $version, $([math]::Round($size / 1MB)) MB)"
    "UWAGA: program dziala z $final - poprzednia paczka nie zostala podmieniona. Zamknij program i uruchom skrypt ponownie."
    exit 2
}
if (Test-Path $final) {
    # Czyscimy zawartosc, nie sam katalog - bywa otwarty w Eksploratorze i wtedy nie da sie go usunac.
    Get-ChildItem $final -Force | Remove-Item -Recurse -Force
} else {
    New-Item -ItemType Directory -Force $final | Out-Null
}
Get-ChildItem $dist -Force | Move-Item -Destination $final
Remove-Item $dist -Recurse -Force
"Paczka: $final  (wersja $version, $([math]::Round($size / 1MB)) MB)"
$zip = "$root\dist\IsoGrowingPlayer-$version-win64.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path $final -DestinationPath $zip -CompressionLevel Optimal
"ZIP: $zip  ($([math]::Round((Get-Item $zip).Length / 1MB)) MB)"
"Modul Companion: $root\dist\$tgz"
