# Starts the same map eight times at once, with the drawing threads and a busy processor. Faults that depend
# on timing (a missing setting, a texture read too late) show up as pictures with almost no colours.
param([string]$Map = 'CREDITS', [int]$Times = 8)
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
$dir = "temp\repeat_$(Get-Date -Format yyyyMMddHHmmss)"
$env:PK_SHOTS = '1000'; $env:PK_SPEED = '1.5'
$runs = 1..$Times | ForEach-Object {
    New-Item -ItemType Directory -Force "$dir\$_" | Out-Null
    $env:PK_SHOT_DIR = "$dir\$_"
    Start-Process 'build\dev\boot_probe.exe' -WindowStyle Hidden -PassThru -RedirectStandardOutput "$dir\$_.log" -ArgumentList `
        'assets\extracted\files\SLUS_204.78', 'assets\extracted\disc\game.bin', "$dir\card$_", 14, 'start@60,start@120', $Map
}
$env:PK_SHOTS = $env:PK_SPEED = $env:PK_SHOT_DIR = $null
$runs | Wait-Process -Timeout 60
Add-Type -AssemblyName System.Drawing
$failed = 0
1..$Times | ForEach-Object {
    $colours = @{}; $file = "$root\$dir\$_\${Map}_1000.png"
    if (Test-Path $file) {
        $b = [Drawing.Bitmap]::FromFile($file)
        for ($y = 4; $y -lt $b.Height; $y += 16) { for ($x = 4; $x -lt $b.Width; $x += 16) { $colours[$b.GetPixel($x, $y).ToArgb()] = 1 } }
        $b.Dispose()
    }
    if ($colours.Count -lt 50) { $failed++; "FAIL  start $_ ($($colours.Count) colours)" } else { "ok    start $_ ($($colours.Count) colours)" }
}
"$Times starts, $failed failures"
exit $failed