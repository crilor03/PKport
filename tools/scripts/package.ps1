# The last step: builds PKGame.exe and "PK Launcher.exe", puts them in dist and makes the portable package. The programs in the
# package differ only in their icon, which is this project's own and not a picture of the game.
# Refuses when the last full test run failed or is older than the sources.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
Set-Location $root
$version = [regex]::Match((Get-Content engine\core\core.h -Raw), 'kEngineVersion = "([\d.]+)"').Groups[1].Value
$passed = Get-Item "$root\logs\tests_passed.txt" -ErrorAction SilentlyContinue
$newest = Get-ChildItem engine, launcher, src, tests -Recurse -File | Where-Object { $_.Name -ne 'package_test.ps1' -and $_.Extension -notin '.in', '.ico' } | Sort-Object LastWriteTime | Select-Object -Last 1
if (-not $passed -or $passed.LastWriteTime -lt $newest.LastWriteTime) { "Run tests\run_all.ps1 first: no passed run is newer than $($newest.Name)."; exit 1 }

foreach ($kind in 'release', 'public') { & "$PSScriptRoot\build.ps1" -Target $kind; if ($LASTEXITCODE) { exit 1 } }
$out = "$root\dist"
$stage = "$root\temp\package\PK Port $version"
if (Test-Path "$root\temp\package") { Remove-Item "$root\temp\package" -Recurse -Force -Confirm:$false }
foreach ($d in $out, $stage, "$stage\config", "$stage\mods", "$stage\saves", "$stage\tools\mame", "$stage\docs", "$stage\licenses") { New-Item -ItemType Directory -Force $d | Out-Null }

$programs = 'PKGame.exe', 'PK Launcher.exe', 'SDL3.dll'
Copy-Item ($programs | ForEach-Object { "$root\build\public\$_" }) $stage
Copy-Item tools\mame\chdman.exe "$stage\tools\mame"
foreach ($f in 'README', 'MODDING_GUIDE', 'SAVE_SYSTEM', 'RETROACHIEVEMENTS', 'THIRD_PARTY', 'VALIDATION', 'CHANGELOG') { Copy-Item "docs\$f.md" "$stage\docs" }
Copy-Item third_party\sdl3\SDL3-3.4.22\LICENSE.txt "$stage\licenses\SDL3.txt"
Copy-Item third_party\rcheevos\LICENSE "$stage\licenses\rcheevos.txt"
Copy-Item tools\mame\COPYING "$stage\licenses\MAME chdman.txt"
$llvm = "$root\tools\llvm-mingw\llvm-mingw-20261215-ucrt-x86_64"
Get-ChildItem $llvm -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '^(LICENSE|COPYING)' -and $_.FullName -notmatch 'python' } | Select-Object -First 6 | ForEach-Object { Copy-Item $_.FullName "$stage\licenses\toolchain $($_.Directory.Name) $($_.BaseName).txt" }
$u = New-Object Text.UTF8Encoding $false
[IO.File]::WriteAllText("$stage\mods\README.txt", "Mods go here. The launcher installs them for you; docs\MODDING_GUIDE.md tells how to make one.`r`n", $u)
[IO.File]::WriteAllText("$stage\saves\README.txt", "Your saves appear here.`r`n", $u)
[IO.File]::WriteAllText("$stage\READ ME FIRST.txt", @"
PK Port $version - unofficial

1. Start "PK Launcher.exe".
2. Choose your own disc image (CHD) of PK: Out of the Shadows, SLUS-20478, the American version for PlayStation 2. It is checked and
   copied; the image is only read. It is not included: make it from your own disc.
3. Press PLAY.

Needs Windows 10 or 11, 64 bit, a graphics card with Direct3D 11 and about 1.5 GB of free space.
Windows may warn about an unknown publisher, because the programs are not signed.

No disc image, sound, level, film or picture of the game is in this package. PKGame.exe was made by translating the game's own program
and is derived from it. PK: Out of the Shadows belongs to its owners (Disney, Ubisoft); this project is not connected with them.

------------------------------------------------------------------------------------------

1. Avvia "PK Launcher.exe".
2. Scegli la tua immagine del disco (CHD) di PK: Out of the Shadows, SLUS-20478, la versione americana per PlayStation 2. Viene
   controllata e copiata; l'immagine viene solo letta. Non $([char]0xE8) inclusa: va fatta dal proprio disco.
3. Premi GIOCA.

Servono Windows 10 o 11 a 64 bit, una scheda video con Direct3D 11 e circa 1,5 GB liberi.
Windows potrebbe avvisare che l'autore $([char]0xE8) sconosciuto, perch$([char]0xE9) i programmi non sono firmati.

In questo pacchetto non ci sono immagini del disco, suoni, livelli, filmati o immagini del gioco. PKGame.exe nasce dalla traduzione del
programma originale e ne deriva. PK: Out of the Shadows appartiene ai suoi proprietari (Disney, Ubisoft); questo progetto non $([char]0xE8) legato a loro.
"@, (New-Object Text.UTF8Encoding $true))
# Settings as they are at the start, written by the program itself.
& build\dev\core_test.exe defaults "$stage\config\game.ini"
if ($LASTEXITCODE -or -not (Test-Path "$stage\config\game.ini")) { 'the default settings could not be written'; exit 1 }

# Nothing of the disc may be inside: no file of the game, by content, and no large piece of one.
$own = @{}
Get-ChildItem assets\extracted\files -Recurse -File | ForEach-Object { $own[(Get-FileHash $_.FullName -Algorithm MD5).Hash] = $_.Name }
$found = Get-ChildItem $stage -Recurse -File | Where-Object { $own.ContainsKey((Get-FileHash $_.FullName -Algorithm MD5).Hash) -or $_.Extension -in '.chd', '.bin', '.cue', '.lvl', '.pss', '.irx', '.token' }
if ($found) { "game data in the package: $($found.Name -join ', ')"; exit 1 }

$zip = "$out\PK-Port-$version-portable.zip"
if (Test-Path $zip) { Remove-Item $zip -Confirm:$false }
& "$env:SystemRoot\System32\tar.exe" -a -cf $zip -C "$root\temp\package" "PK Port $version"
if ($LASTEXITCODE) { exit 1 }
# In dist itself the programs use the data, saves and mods of the project folder around them.
Copy-Item ($programs | ForEach-Object { "$root\build\release\$_" }) $out -Force
"dist: $((Get-ChildItem $out -File | ForEach-Object { "$($_.Name) ($([math]::Round($_.Length / 1MB, 1)) MB)" }) -join ', ')"
