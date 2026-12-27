# Pictures for the launcher, taken from the player's own installed game: pieces of its menu, its lettering and
# views of its levels. They go to assets/processed/launcher, are never committed and never distributed.
# Without them the launcher draws plain shapes instead. About 40 seconds.
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
Set-Location $root
$out = "$root\assets\processed\launcher"
$work = "temp\art_$(Get-Date -Format yyyyMMddHHmmss)"
foreach ($d in $out, "$work\mods", "$work\config", "$work\saves") { New-Item -ItemType Directory -Force $d | Out-Null }
function Start-Game($map, $seconds, $shots, $buttons, $dump) {
    New-Item -ItemType Directory -Force "$work\$map" | Out-Null
    $env:PK_SPEED = '0'; $env:PK_SHOTS = $shots; $env:PK_SHOT_DIR = "$work/$map" -replace '\\', '/'; $env:PK_ASPECT = '1.7778'; $env:PK_SCALE = '2'
    if ($dump) { $env:PK_MODS = $work -replace '\\', '/'; $env:PK_DUMP = '1' }
    Start-Process 'build\dev\boot_probe.exe' -WindowStyle Hidden -PassThru -RedirectStandardOutput "$work\$map.log" -ArgumentList `
        'assets\extracted\files\SLUS_204.78', 'assets\extracted\disc\game.bin', "$work\card_$map", $seconds, $buttons, $map
    foreach ($v in 'PK_SPEED', 'PK_SHOTS', 'PK_SHOT_DIR', 'PK_ASPECT', 'PK_SCALE', 'PK_MODS', 'PK_DUMP') { Remove-Item "Env:$v" -ErrorAction SilentlyContinue }
}
$start = 'start@60,start@120,start@500'
$j = @(Start-Game 'MAP1' 14 '1000' 'start@60,start@120' $true)
$j += Start-Game 'CREDITS' 14 '1000' 'start@60,start@120' $true
$j += Start-Game 'WLD1LV2' 30 '900,2200' $start $true
$j += Start-Game 'WLD2LV1' 34 '2200' $start $false
$j += Start-Game 'WLD3LV1' 34 '2200' $start $false
$j += Start-Game 'BOSS6' 34 '2200' $start $false
$j | Wait-Process -Timeout 60
$j = @(Start-Game 'WLD2LV2' 30 '2200' $start $false)
$j += Start-Game 'WLD4LV1' 45 '3400' $start $false
$j += Start-Game 'ZONMAP' 40 '2400' $start $false
$j | Wait-Process -Timeout 70

Add-Type -AssemblyName System.Drawing
# The game keeps its textures upside down.
$pieces = @{ ring = '29fba4b7'; font = '9a6087e3'; sphere = '27b1ad6b'; medal = '8d62d2ee'; green = '32b03d11'; pink = 'd3e857e2' }
foreach ($p in $pieces.GetEnumerator()) {
    $f = Get-ChildItem "$work\cache\dump\textures" -Filter "$($p.Value)*.png" | Select-Object -First 1
    if (-not $f) { "missing: $($p.Key)"; continue }
    $i = [Drawing.Bitmap]::FromFile($f.FullName)
    $i.RotateFlip('RotateNoneFlipY')
    $i.Save("$out\$($p.Key).png", [Drawing.Imaging.ImageFormat]::Png)
    $i.Dispose()
}
foreach ($v in @('WLD1LV2', 2200), @('WLD2LV1', 2200), @('WLD3LV1', 2200), @('BOSS6', 2200), @('WLD2LV2', 2200), @('WLD4LV1', 3400), @('ZONMAP', 2400), @('WLD1LV2', 900)) {
    $f = "$work\$($v[0])\$($v[0])_$($v[1]).png"
    if (-not (Test-Path $f)) { "missing: view of $($v[0])"; continue }
    Copy-Item $f "$out\$(if ($v[1] -eq 900) { 'title' } else { $v[0].ToLower() }).png" -Force
}
"$((Get-ChildItem $out).Count) pictures in assets\processed\launcher"
