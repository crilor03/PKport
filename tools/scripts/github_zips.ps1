# The two files for a release on GitHub, in the project's folder: PK-Port-<version>.zip, the package with the source beside it,
# and PK-Port-<version>-source.zip alone. The source is what was committed last, so commit first; the package is the one in dist.
# Refuses when anything of the disc, or the name of this computer's user, is found inside.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
Set-Location $root
$env:PATH = "$root\tools\git\cmd;$env:PATH"
$version = [regex]::Match((Get-Content engine\core\core.h -Raw), 'kEngineVersion = "([\d.]+)"').Groups[1].Value
if (git status --porcelain) { 'Something is not committed yet.'; exit 1 }
$package = "$root\dist\PK-Port-$version-portable.zip"
if (-not (Test-Path $package)) { "Run tools\scripts\package.ps1 first: no $package."; exit 1 }
$work = "$root\temp\github"
if (Test-Path $work) { Remove-Item "$root\temp\github" -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force "$work\package", "$work\source" | Out-Null
$tar = "$env:SystemRoot\System32\tar.exe"

$source = "$root\PK-Port-$version-source.zip"
git archive --format=zip "--prefix=PK Port $version source/" -o $source HEAD
if ($LASTEXITCODE) { exit 1 }
& $tar -xf $source -C "$work\source"
& $tar -xf $package -C "$work\package"
if ($LASTEXITCODE) { exit 1 }

$own = @{}
Get-ChildItem assets\extracted\files, assets\processed -Recurse -File | ForEach-Object { $own[(Get-FileHash $_.FullName -Algorithm MD5).Hash] = $_.Name }
$medal = if (Test-Path build\pk.ico) { (Get-FileHash build\pk.ico -Algorithm MD5).Hash }
$latin = [Text.Encoding]::GetEncoding(28591)
$person = @($env:USERNAME, (Split-Path $env:USERPROFILE -Leaf)) + ($env:USERNAME -split '\s+') | Where-Object { $_.Length -gt 3 } | Select-Object -Unique
$bad = @()
foreach ($f in Get-ChildItem $work -Recurse -File) {
    $hash = (Get-FileHash $f.FullName -Algorithm MD5).Hash
    if ($own.ContainsKey($hash) -or $hash -eq $medal) { $bad += "$($f.Name) comes from the disc" }
    if ($f.Extension -in '.chd', '.iso', '.bin', '.cue', '.img', '.elf', '.irx', '.lvl', '.ptr', '.pss', '.token') { $bad += "$($f.Name) looks like a file of the game" }
    if ($f.FullName -match '\\build\\generated\\') { $bad += "$($f.Name) is translated code" }
    $text = $latin.GetString([IO.File]::ReadAllBytes($f.FullName))
    foreach ($w in $person) { if ($text.IndexOf($w, [StringComparison]::OrdinalIgnoreCase) -ge 0) { $bad += "$($f.Name) holds the name of this computer's user" } }
}
if ($bad) { Remove-Item $source -Confirm:$false; $bad; exit 1 }

$folder = (Get-ChildItem "$work\package" -Directory | Select-Object -First 1).Name
Copy-Item $source "$work\package\$folder"
$zip = "$root\PK-Port-$version.zip"
if (Test-Path $zip) { Remove-Item $zip -Confirm:$false }
& $tar -a -cf $zip -C "$work\package" $folder
if ($LASTEXITCODE) { exit 1 }
Get-Item $zip, $source | ForEach-Object { "$($_.Name)  $([math]::Round($_.Length / 1MB, 1)) MB" }
"checked $(@(Get-ChildItem $work -Recurse -File).Count) files: nothing of the disc, nothing private"