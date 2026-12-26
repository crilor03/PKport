# Wide view, pictures in between and showing pictures early. About 90 seconds, five runs at a time.
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
$dir = "temp\picture_$(Get-Date -Format yyyyMMddHHmmss)"
$maps = 'WLD1LV3', 'WLD2LV2', 'MAP1'
$failed = 0; $count = 0
function Check($name, $ok) { $script:count++; if ($ok) { "ok    $name" } else { "FAIL  $name"; $script:failed++ } }
function Start-Run($kind, $map, $settings) {
    New-Item -ItemType Directory -Force "$dir\$kind" | Out-Null
    $settings.PK_SPEED = '0'; $settings.PK_SHOT_DIR = "$dir\$kind" -replace '\\', '/'
    foreach ($k in $settings.Keys) { Set-Item "Env:$k" $settings[$k] }
    $p = Start-Process 'build\dev\boot_probe.exe' -WindowStyle Hidden -PassThru -RedirectStandardOutput "$dir\$kind\$map.log" -ArgumentList `
        'assets\extracted\files\SLUS_204.78', 'assets\extracted\disc\game.bin', "$dir\card_$kind$map", 45, $(if ($map -eq 'MAP1') { 'start@60,start@120' } else { 'bot:6' }), $map
    foreach ($k in $settings.Keys) { Remove-Item "Env:$k" }
    $p
}
$running = @()
foreach ($m in $maps) {
    foreach ($run in @('between', @{PK_ASPECT = '1.7778'; PK_BETWEEN = '0,1'; PK_SHOTS = '1900,2299,2300'}), @('plain', @{PK_ASPECT = '1.7778'; PK_SHOTS = '1900,2300'}),
                     @('late', @{PK_ASPECT = '1.7778'; PK_LATE = '1'; PK_SHOTS = '2301'})) {
        while (@($running | Where-Object { -not $_.HasExited }).Count -ge 5) { Start-Sleep -Milliseconds 200 }
        $running += Start-Run $run[0] $m $run[1]
    }
}
$running | Wait-Process -Timeout 100
Add-Type -AssemblyName System.Drawing
# The larger hidden margin wakes other objects, so an automatic player slowly drifts apart from the plain run:
# whole steps are compared early, going back is compared within one run.
foreach ($m in $maps) {
    $b = "$dir\between\${m}"
    $d = @(python -I tests\picture_compare.py "${b}_2299_at1.00.png" "${b}_2300_at1.00.png" "${b}_2299_at1.00.png" "${b}_2300_at0.00.png" "${b}_1900_at1.00.png" "$dir\plain\${m}_1900.png" |
        ForEach-Object { [double]::Parse($_, [Globalization.CultureInfo]::InvariantCulture) })
    if ($m -ne 'MAP1') { Check "$m taken back to the picture before: difference $($d[0]) becomes $($d[1])" ($d.Count -eq 3 -and $d[1] -lt 1.2 -and $d[1] -lt $d[0] / 3) }
    Check "$m whole step is the plain picture (difference $($d[2]))" ($d.Count -eq 3 -and $d[2] -lt 1.5)
    Check "$m shown early is what the console shows later" ((Get-FileHash "$dir\plain\${m}_2300.png").Hash -eq (Get-FileHash "$dir\late\${m}_2301.png").Hash)
    $i = [Drawing.Image]::FromFile((Resolve-Path "$dir\plain\${m}_2300.png")); $w = $i.Width; $i.Dispose()
    Check "$m width $w" ($w -eq $(if ($m -eq 'MAP1') { 640 } else { 853 }))
}
"$count checks, $failed failures"
exit $failed