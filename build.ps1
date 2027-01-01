# Builds everything into out\. Needs git and Visual Studio 2022 or newer with C++ (x64 and x86).
# Little guy himself and RSMods are downloaded if you do not say where you have them.
param([string]$LittleGuy = (Join-Path $PSScriptRoot 'out\little-guy'), [string]$RSMods = (Join-Path $PSScriptRoot 'out\RSMods'))
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot; $out = Join-Path $here 'out'; New-Item -ItemType Directory -Force $out | Out-Null
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
function Get-Code([string]$url, [string]$at, [string]$folder) {
    if (Test-Path $folder) { return }
    git clone -q $url $folder; if ($LASTEXITCODE) { throw "$url did not download" }
    git -C $folder checkout -q $at; if ($LASTEXITCODE) { throw "$url has no $at" }
}
function Invoke-Vc([string]$command) { # one command line in a 64-bit compiler shell
    $bat = Join-Path $out 'step.bat'; Set-Content $bat "@echo off`r`ncall `"$vs\VC\Auxiliary\Build\vcvarsall.bat`" x64 >nul 2>&1`r`ncd /d `"$here`"`r`n$command" -Encoding ascii
    cmd /c "`"$bat`""; if ($LASTEXITCODE) { throw "failed: $command" }
}
Get-Code 'https://github.com/FairlyLittleAlchemist/little-guy.git' 'v0.2.2' $LittleGuy
Get-Code 'https://github.com/Lovrom8/RSMods.git' 'ea6ccb36f5aea5f61e40bd63bbac7dbdbad68035' $RSMods

# The game part: RSMods with this mod in it (32-bit).
$mod = Join-Path $RSMods 'DLL\ExternalMods\LittleGuy'; New-Item -ItemType Directory -Force $mod | Out-Null
Copy-Item (Join-Path $here 'mod\*'), (Join-Path $LittleGuy 'app\chords.h'), (Join-Path $LittleGuy 'app\fingers.h'), (Join-Path $LittleGuy 'app\finger-table.h') $mod -Force
$toolset = 'v' + ((Get-ChildItem "$vs\VC\Tools\MSVC" | Sort-Object { [version]$_.Name } | Select-Object -Last 1).Name -replace '^(\d\d)\.(\d).*', '$1$2')
& "$vs\MSBuild\Current\Bin\MSBuild.exe" "$RSMods\DLL\DLL.vcxproj" /m /nologo /v:m /p:Configuration=Release /p:Platform=Win32 "/p:PlatformToolset=$toolset" "/p:SolutionDir=$RSMods\" /p:PostBuildEventUseInBuild=false
if ($LASTEXITCODE) { throw 'the mod did not build' }
Copy-Item "$RSMods\Installer\Resources\xinput1_3.dll" "$out\xinput1_3.dll" -Force
# The list the RSMods window shows, with his settings in it. RSMods writes it itself.
Remove-Item "$out\mods.manifest.json" -ErrorAction SilentlyContinue
powershell -NoProfile -ExecutionPolicy Bypass -File "$RSMods\DLL\Framework\Tests\BuildAndRun.ps1" -DumpManifest -ManifestPath "$out\mods.manifest.json" | Out-Null
if (-not (Test-Path "$out\mods.manifest.json") -or -not (Select-String -Quiet LittleGuyEnabled "$out\mods.manifest.json")) { throw 'RSMods did not write its settings list' }

# The setup, which is the listener too (64-bit), and its tests.
$cl = "cl /nologo /EHsc /O2 /fp:fast /MT /std:c++17 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /D_USE_MATH_DEFINES /D_CRT_SECURE_NO_WARNINGS /I `"$LittleGuy`" /Foout\"
Invoke-Vc "rc /nologo /i `"$LittleGuy`" /fo out\setup.res setup\setup.rc"
Invoke-Vc "$cl setup\main.cpp `"$LittleGuy\engine\Resampler.cpp`" out\setup.res /Feout\LittleGuy-Rocksmith-Setup.exe /link /SUBSYSTEM:WINDOWS"
Invoke-Vc "$cl tests\listen_test.cpp /Feout\listen_test.exe"
Invoke-Vc "$cl tests\hand_test.cpp /Feout\hand_test.exe && out\hand_test.exe"
Invoke-Vc "$cl tests\song_test.cpp /Feout\song_test.exe && out\song_test.exe"
& (Join-Path $here 'tests\install_test.ps1'); if ($LASTEXITCODE) { throw 'adding and removing him does not work' }

# The same files as a zip, for people who like to do it by hand.
$zip = Join-Path $out 'zip'; Remove-Item $zip -Recurse -Force -ErrorAction SilentlyContinue; New-Item -ItemType Directory "$zip\LittleGuy" | Out-Null
Copy-Item "$out\xinput1_3.dll" $zip; Copy-Item "$out\LittleGuy-Rocksmith-Setup.exe" "$zip\LittleGuy\LittleGuy.exe"; Copy-Item "$out\mods.manifest.json" $zip; Copy-Item "$here\mod\BY-HAND.txt", "$here\THIRD_PARTY.md", "$LittleGuy\app\LICENSE-chords-db.txt", "$LittleGuy\app\LICENSE-DadaGP.txt" $zip
Compress-Archive "$zip\*" "$out\LittleGuy-Rocksmith-by-hand.zip" -Force
Get-ChildItem $out -File | Where-Object Name -match '^LittleGuy.*(exe|zip)$|xinput' | Select-Object Name, Length
