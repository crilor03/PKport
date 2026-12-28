# One continuous game from the menu to the credits and back, following tests/playthrough.txt.
# The hero is carried to each exit and fights are marked as won; the rest is the original game.
$root = (Resolve-Path "$PSScriptRoot\..").Path
$base = "$root\temp\playthrough_$(Get-Date -Format yyyyMMddHHmmss)"
$env:PK_TOUR = "$root\tests\playthrough.txt"; $env:PK_SPEED = '0'; $env:PK_VIDEOS = '1'; $env:PK_JUDGE = $base -replace '\\', '/'
New-Item -ItemType Directory -Force "$base\config" | Out-Null
$p = Start-Process "$root\build\dev\boot_probe.exe" -WindowStyle Hidden -PassThru -WorkingDirectory $root -RedirectStandardOutput "$base.log" `
    -ArgumentList 'assets\extracted\files\SLUS_204.78', 'assets\extracted\disc\game.bin', "`"$base`"", 600
$env:PK_TOUR = $env:PK_SPEED = $env:PK_VIDEOS = $env:PK_JUDGE = $null
$p | Wait-Process -Timeout 620
$text = [IO.File]::ReadAllText("$base.log")
$order = 'MAP1 WLD1LV1 WLD1LV2 WLD1LV3 WLD1LV4 WLD2LV1 WLD2LV2 WLD2LV3 BOSS6 WLD3LV1 WLD3LV2 WLD3LV3 WLD4LV1 ZONMAP CREDITS MAP1'
$seen = ([regex]::Matches($text, 'tour: map \d+ (\w+)') | ForEach-Object { $_.Groups[1].Value }) -join ' '
$save = Get-ChildItem $base -Recurse -Filter 'BASLUS-20478pksave' -File -ErrorAction SilentlyContinue
$won = ([regex]::Matches($text, '(?m)^popup: ([^|]+) \| (Finish|Defeat|Cross)[^\n]*, (\d+) into it') | ForEach-Object { $_.Groups[1].Value }) -join ', '
$checks = [ordered]@{
    'each level and boss unlocks its achievement at its end' = $won -eq 'Out of the Observatory, Lab Work, A Spanner in the Works, Cold Feet, High Noon, You Were Never Here, Mind the Drop, Zoster Goes Down, Not a Clean Job, We Interrupt This Programme, No Autographs, Please, Unexpected Passenger, The Shadow Lifts'
    'maps in the order of the game'    = $seen -eq $order
    'back in the menu after the credits' = $text.Contains('STOP: tour finished')
    'final video shown whole'          = $text -match "outro\.pss' track 0, 1204 pictures, \d+ late, 0 errors\s"
    'no untranslated vertex program'   = $text.Contains('untranslated programs 0')
    'saved during play'                = $save -and $save.LastWriteTime -gt $p.StartTime.AddSeconds(20)
}
$failed = 0
foreach ($c in $checks.GetEnumerator()) { if ($c.Value) { "ok    $($c.Key)" } else { "FAIL  $($c.Key)"; $failed++ } }
if ($seen -ne $order) { "      seen: $seen" }
"$($checks.Count) checks, $failed failures"
exit $failed