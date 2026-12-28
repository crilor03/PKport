# The free camera, and marks and fog in a wide or in-between picture. About 40 seconds, six runs at once.
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
$dir = "temp\camera_$(Get-Date -Format yyyyMMddHHmmss)"
$script:checks = 0; $script:bad = 0
function Check($name, $ok) { $script:checks++; if ($ok) { "ok    $name" } else { "FAIL  $name"; $script:bad++ } }
function Start-Run($name, $map, $seconds, $buttons, $settings) {
    New-Item -ItemType Directory -Force "$dir\$name" | Out-Null
    $settings.PK_SPEED = '0'; $settings.PK_SHOT_DIR = "$dir\$name" -replace '\\', '/'
    foreach ($k in $settings.Keys) { Set-Item "Env:$k" $settings[$k] }
    $p = Start-Process build\dev\boot_probe.exe -WindowStyle Hidden -PassThru -RedirectStandardOutput "$dir\$name.log" -ArgumentList 'assets\extracted\files\SLUS_204.78', 'assets\extracted\disc\game.bin', "$dir\card_$name", $seconds, $buttons, $map
    foreach ($k in $settings.Keys) { Remove-Item "Env:$k" }
    $p
}
$all = @(
    (Start-Run 'turn' 'Wld2Lv2' 20 'start@60' @{ PK_SHOTS = '1700'; PK_CAMERA = '1520:45:2:0'; PK_CAMERA_LOG = '1'; PK_STICK = '1600:40:128:128:128:0:0' }),
    (Start-Run 'release' 'Wld2Lv3' 30 'bot:35' @{ PK_END = '1912'; PK_CAMERA = '1670:20:1.5:0'; PK_CAMERA_FROM = '1669'; PK_CAMERA_PATH = '1'; PK_STICK = '1700:150:128:128:128:128:200' }),
    (Start-Run 'first_person' 'Wld1Lv2' 30 'start@60' @{ PK_END = '1862'; PK_CAMERA = '1560:20:1.5:0'; PK_CAMERA_FROM = '1500'; PK_CAMERA_PATH = '1'; PK_SHOTS = '1860'; PK_STICK = '1700:100:128:128:128:128:800' }),
    (Start-Run 'off' 'Wld2Lv2' 20 'start@60' @{ PK_SHOTS = '1700'; PK_CAMERA_LOG = '1'; PK_STICK = '1600:12:128:128:128:0:0' }),
    (Start-Run 'mark43' 'Wld2Lv2' 30 'bot:11' @{ PK_SHOTS = '2324'; PK_STICK = '2310:280:128:128:128:128:200' }),
    (Start-Run 'mark169' 'Wld2Lv2' 30 'bot:11' @{ PK_SHOTS = '2324'; PK_ASPECT = '1.7778'; PK_STICK = '2310:280:128:128:128:128:200' }),
    (Start-Run 'fog' 'Wld1Lv1' 25 'bot:3' @{ PK_SHOTS = '1700,1900'; PK_ASPECT = '1.7778'; PK_BETWEEN = '0,1' }),
    (Start-Run 'wild' 'Wld1Lv3' 25 'bot:5' @{ PK_SHOTS = '1700'; PK_CAMERA = '1'; PK_CAMERA_LOG = '1' }))
$all | Wait-Process -Timeout 100
foreach ($p in $all) { if (-not $p.HasExited) { $p.Kill() } }
$lines = @(Select-String "$dir\turn.log" -Pattern '^camera: mine (\S+) \S+ far (\S+), theirs (\S+); hero faces (\S+) at (\S+) (\S+)' | ForEach-Object { $g = $_.Matches[0].Groups; , @(1..6 | ForEach-Object { [double]::Parse($g[$_].Value, [Globalization.CultureInfo]::InvariantCulture) }) })
if ($lines.Count -gt 10) {
    $turned = [math]::IEEERemainder($lines[-1][0] - $lines[0][0], 360)
    Check "the camera went $([math]::Round($turned, 1)) degrees round the hero, asked for -90" ([math]::Abs($turned + 90) -lt 2)
    $right = [math]::IEEERemainder($lines[-1][3] - $lines[-1][0] - 180, 360)      # the game itself lets a few degrees pass
    Check "forward goes away from the camera (off by $([math]::Round($right)) degrees)" ([math]::Abs($right) -lt 12)
} else { Check 'the free camera ran' $false }
# back from a target (R2) and from first person (R1), the hero standing still: the largest change of the camera's speed from one picture to the next
foreach ($t in @('release', 1850, 'a target'), @('first_person', 1800, 'first person')) {
    $path = @(Select-String "$dir\$($t[0]).log" -Pattern '^path (\d+): (\S+) (\S+) (\S+) looks' | ForEach-Object { $g = $_.Matches[0].Groups; , @(1..4 | ForEach-Object { [double]::Parse($g[$_].Value, [Globalization.CultureInfo]::InvariantCulture) }) } | Where-Object { $_[0] -ge $t[1] - 2 -and $_[0] -le $t[1] + 60 })
    $jolt = 0.0
    for ($i = 2; $i -lt $path.Count; $i++) { if ($path[$i][0] - $path[$i - 2][0] -ne 2) { continue }; $s = 0; foreach ($k in 1, 2, 3) { $s += [math]::Pow($path[$i][$k] - 2 * $path[$i - 1][$k] + $path[$i - 2][$k], 2) }; $jolt = [math]::Max($jolt, [math]::Sqrt($s)) }
    Check "back from $($t[2]) the camera moves without a jolt ($([math]::Round($jolt, 3)) units)" ($path.Count -gt 50 -and $jolt -lt 0.06)
}
Check 'without the setting the game keeps its own camera' (-not (Select-String "$dir\off.log" -Pattern '^camera: mine' -Quiet))
Check 'a random player with the free camera: nothing stops' (@(Select-String "$dir\wild.log" -Pattern '^camera: mine').Count -gt 20 -and (Select-String "$dir\wild.log" -Pattern '^STOP: time limit' -Quiet) -and -not (Select-String "$dir\wild.log" -Pattern '^CRASH' -Quiet))
Add-Type -AssemblyName System.Drawing
# The middle of the wide picture is the 4:3 one, marks round an enemy included. The panels move to the sides.
$a = [Drawing.Bitmap]::FromFile((Resolve-Path "$dir\mark43\Wld2Lv2_2324.png")); $b = [Drawing.Bitmap]::FromFile((Resolve-Path "$dir\mark169\Wld2Lv2_2324.png")); $n = 0; $green = 0
$shift = ($b.Width - $a.Width) / 2
for ($y = 100; $y -lt 260; $y += 2) { for ($x = 300; $x -lt 560; $x += 2) {
    $p = $a.GetPixel($x, $y); $q = $b.GetPixel([math]::Min($b.Width - 1, [int]($x + $shift)), $y)
    if ($p.G -gt $p.R + 40 -and $p.G -gt $p.B + 40) { $green++; if (-not ($q.G -gt $q.R + 15 -and $q.G -gt $q.B + 15)) { $n++ } }
} }
$a.Dispose(); $b.Dispose()
Check "marks round an enemy are where they belong in a wide picture ($($green - $n) of $green green points)" ($green -gt 25 -and $n -lt $green * 0.35)
foreach ($f in 1700, 1900) {
    $d = [double]::Parse((python -I tests\picture_compare.py "$dir\fog\Wld1Lv1_${f}_at0.00.png" "$dir\fog\Wld1Lv1_${f}_at1.00.png"), [Globalization.CultureInfo]::InvariantCulture)
    Check "fog in a picture in between has no edges (difference $d)" ($d -lt 9)
}
"$script:checks checks, $script:bad failures; pictures in $dir"
exit $script:bad
