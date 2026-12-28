# One continuous game from the menu to the credits and back, following tests/playthrough.txt.
# The hero is carried to each exit and fights are marked as won; the rest is the original game.
$root = (Resolve-Path "$PSScriptRoot\..").Path
$base = "$root\temp\playthrough_$(Get-Date -Format yyyyMMddHHmmss)"
$env:PK_TOUR = "$root\tests\playthrough.txt"; $env:PK_SPEED = '0'; $env:PK_VIDEOS = '1'; $env:PK_JUDGE = $base -replace '\\', '/'
& "$PSScriptRoot\site_list.ps1" $base
$p = Start-Process "$root\build\dev\boot_probe.exe" -WindowStyle Hidden -PassThru -WorkingDirectory $root -RedirectStandardOutput "$base.log" `
    -ArgumentList 'assets\extracted\files\SLUS_204.78', 'assets\extracted\disc\game.bin', "`"$base`"", 600
$env:PK_TOUR = $env:PK_SPEED = $env:PK_VIDEOS = $env:PK_JUDGE = $null
$p | Wait-Process -Timeout 620
$text = [IO.File]::ReadAllText("$base.log")
$order = 'MAP1 WLD1LV1 WLD1LV2 WLD1LV3 WLD1LV4 WLD2LV1 WLD2LV2 WLD2LV3 BOSS6 WLD3LV1 WLD3LV2 WLD3LV3 WLD4LV1 ZONMAP CREDITS MAP1'
$seen = ([regex]::Matches($text, 'tour: map \d+ (\w+)') | ForEach-Object { $_.Groups[1].Value }) -join ' '
$save = Get-ChildItem $base -Recurse -Filter 'BASLUS-20478pksave' -File -ErrorAction SilentlyContinue
$won = ([regex]::Matches($text, "(?m)^achievements: unlocked '([^']+)' on this computer") | ForEach-Object { $_.Groups[1].Value } | Where-Object { $_ -notin 'First Rescue', 'Search Party', 'Nobody Left Behind', 'Half the Faculty', 'The Way Up', 'Full House' }) -join ', '
$site = ([regex]::Matches($text, '(?m)^popup: (T\d+|PK) ') | ForEach-Object { $_.Groups[1].Value }) -join ' '
$rescues = @([regex]::Matches($text, '(?m)^achievements: unlocked (519\d+|50420[12]) ')).Count
$checks = [ordered]@{
    'each level and boss unlocks its achievement at its end' = $won -eq 'Out of the Observatory, Lab Work, A Spanner in the Works, Cold Feet, High Noon, You Were Never Here, Mind the Drop, Zoster Goes Down, Not a Clean Job, We Interrupt This Programme, No Autographs, Please, Unexpected Passenger, The Shadow Lifts'
    'so do those of the site''s list, with no station used and unhurt' = $site -eq 'T504188 T504189 T504190 T504191 T504192 T540219 T504193 T504194 T504195 PK T504196 T504197 T540220 T504198 T504199 T504200 T522123'
    'all scientists: one message for twelve achievements' = $rescues -eq 12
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