# Adds and removes him in made-up game folders and compares every file before and after.
param([string]$Exe = (Join-Path $PSScriptRoot '..\out\LittleGuy-Rocksmith-Setup.exe'))
$Exe = (Resolve-Path $Exe).Path; $root = Join-Path ([IO.Path]::GetTempPath()) "little-guy-test-$PID"; $bad = 0
function Get-State($d) { (Get-ChildItem $d -Recurse | Sort-Object FullName | ForEach-Object { $_.FullName.Substring($d.Length) + ' ' + $(if ($_.PSIsContainer) { 'folder' } else { (Get-FileHash $_.FullName).Hash }) }) -join "`n" }
function Invoke-Guy([string]$what, [string]$d) { (Start-Process $Exe -ArgumentList $what, "`"$d`"" -PassThru -Wait).ExitCode }
function Test-That([bool]$ok, [string]$what) { if ($ok) { "ok   $what" } else { "BAD  $what"; $script:bad++ } }
foreach ($had in $true, $false) {
    $d = Join-Path $root "Rock smith $had"; New-Item -ItemType Directory $d | Out-Null; Set-Content "$d\Rocksmith2014.exe" 'game'; Set-Content "$d\RS_ASIO.dll" 'asio'
    if ($had) { Set-Content "$d\xinput1_3.dll" 'their RSMods'; Set-Content "$d\RSMods.ini" 'their settings' }
    $before = Get-State $d; $name = if ($had) { 'with RSMods' } else { 'without RSMods' }
    Test-That ((Invoke-Guy '--add' $d) -eq 0) "$name, added"
    Test-That ((Get-Item "$d\xinput1_3.dll").Length -gt 1MB -and (Test-Path "$d\LittleGuy\LittleGuy.exe")) "$name, both parts are there"
    Test-That ((Invoke-Guy '--add' $d) -eq 0) "$name, added again (an update)"
    Set-Content "$d\RSMods.ini" 'changed while playing'; Set-Content "$d\RSMods_debug.txt" 'log'
    Test-That ((Invoke-Guy '--remove' $d) -eq 0) "$name, removed"
    if ($had) { Remove-Item "$d\RSMods_debug.txt" -ErrorAction SilentlyContinue }
    Test-That ((Get-State $d) -eq $before) "$name, every file as before"
}
$d = Join-Path $root 'empty'; New-Item -ItemType Directory $d | Out-Null; Test-That ((Invoke-Guy '--add' $d) -ne 0 -and -not (Get-ChildItem $d)) 'a folder without the game stays untouched'
Remove-Item $root -Recurse -Force; "$bad wrong"; exit $bad
