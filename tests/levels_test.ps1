# Loads every map with the original code, presses jump and attack, and checks that each one
# keeps running, draws a real picture and hears its sounds. About 80 seconds, four at a time.
param([string[]]$Maps = @('MAP1','ZONMAP','WLD1LV1','WLD1LV2','WLD1LV3','WLD1LV4','WLD2LV1','WLD2LV2','WLD2LV3','WLD3LV1','WLD3LV2','WLD3LV3','WLD4LV1','BOSS6','CREDITS'))
$root = (Resolve-Path "$PSScriptRoot\..").Path
$dir = "$root\temp\levels_$(Get-Date -Format yyyyMMddHHmmss)"
New-Item -ItemType Directory -Force $dir | Out-Null
$env:PK_SHOTS = '1500'; $env:PK_SHOT_DIR = $dir; $env:PK_SPEED = '1.5'
$buttons = 'start@60,start@120,' + ((0..9 | ForEach-Object { "cross@$(1300 + 60 * $_),square@$(1330 + 60 * $_)" }) -join ',')
$running = @(); $failed = 0
foreach ($m in $Maps) {
    while (@($running | Where-Object { -not $_.HasExited }).Count -ge 4) { Start-Sleep -Milliseconds 200 }
    $running += Start-Process "$root\build\dev\boot_probe.exe" -WindowStyle Hidden -PassThru -WorkingDirectory $root -RedirectStandardOutput "$dir\$m.log" `
        -ArgumentList 'assets\extracted\files\SLUS_204.78', 'assets\extracted\disc\game.bin', "`"$dir\card_$m`"", 19, $buttons, $m
}
$running | Wait-Process -Timeout 60
$env:PK_SHOTS = $env:PK_SHOT_DIR = $env:PK_SPEED = $null
Add-Type -AssemblyName System.Drawing
foreach ($m in $Maps) {
    $t = [IO.File]::ReadAllText("$dir\$m.log"); $problems = @()
    if (-not $t.Contains('STOP: time limit reached')) { $problems += ([regex]::Match($t, '(STOP|CRASH):[^\n]*').Value) }
    if ($t -notmatch 'untranslated programs 0') { $problems += 'untranslated vertex program' }
    if ($t -notmatch 'sound: (\d+) samples, \1 loaded') { $problems += 'samples missing' }
    $colours = @{}
    if (Test-Path "$dir\${m}_1500.png") {
        $b = [Drawing.Bitmap]::FromFile("$dir\${m}_1500.png")
        for ($y = 4; $y -lt $b.Height; $y += 16) { for ($x = 4; $x -lt $b.Width; $x += 16) { $colours[$b.GetPixel($x, $y).ToArgb()] = 1 } }
        $b.Dispose()
    }
    if ($colours.Count -lt 20) { $problems += "picture nearly empty ($($colours.Count) colours)" }
    if ($problems) { $failed++; "FAIL  ${m}: $($problems -join '; ')" } else { "ok    $m ($($colours.Count) colours sampled)" }
}
"$($Maps.Count) maps, $failed failures; pictures in $dir"
exit $failed
