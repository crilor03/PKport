# Runs the real start-up twice at the same time, about 20 seconds: once pressing cross
# in the menu and once without, so that a reaction can only come from the pad.
$root = (Resolve-Path "$PSScriptRoot\..").Path
$base = "$root\temp\boot_test_$(Get-Date -Format yyyyMMddHHmmss)"
$runs = @{ press = 'start@60,start@120,cross@700'; control = 'start@60,start@120' }
$jobs = foreach ($k in $runs.Keys) {
    Start-Process "$root\build\dev\boot_probe.exe" -WindowStyle Hidden -PassThru -WorkingDirectory $root `
        -RedirectStandardOutput "${base}_$k.log" -ArgumentList 'assets\extracted\files\SLUS_204.78',
        'assets\extracted\disc\game.bin', "`"${base}_$k`"", 20, $runs[$k]
}
$jobs | Wait-Process -Timeout 60
$text = [IO.File]::ReadAllText("${base}_press.log")
$control = [IO.File]::ReadAllText("${base}_control.log")
$level = [IO.File]::ReadAllBytes("$root\assets\extracted\files\GAMEBIN\MAP1\MAP1.LVL")
$checksum = '0x{0:x8}' -f [BitConverter]::ToUInt32($level, 4)      # FIX checksum the level was built for
$music = [regex]::Match($text, 'stream \d+: compressed 2 ch 22050 Hz, playing')
$checks = [ordered]@{
    'save system ready'                 = $text.Contains('Init SVG ok')
    'sound engine ready'                = $text.Contains('Sound initialised')
    'pad opened'                        = -not $text.Contains('failed to scePad')
    "FIX checksum matches ($checksum)"  = $text.Contains("fix checksum: $checksum")
    'MAP1 loaded'                       = $text.Contains('Loaded 70 texture in bloc 1')
    'all samples loaded'                = $text -match 'sound \(silent\): (\d+) samples, \1 loaded'
    'music stream advancing'            = $music.Success
    'menu reacts to the pad'            = $text.Contains("'BASLUS-20478pksave") -and -not $control.Contains("'BASLUS-20478pksave")
    'ran until the time limit'          = $text.Contains('STOP: time limit reached')
}
$failed = 0
foreach ($c in $checks.GetEnumerator()) { if ($c.Value) { "ok    $($c.Key)" } else { "FAIL  $($c.Key)"; $failed++ } }
"$($checks.Count) checks, $failed failures"
exit $failed
