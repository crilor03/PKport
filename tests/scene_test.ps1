# Scenes, targets and moving characters. About a minute, at most twelve runs at once:
# the enemy's green figure with the free camera, holding a button to skip (also the engine's own films), one press for the
# makers' names, changing target, the right stick and the left one in the hints and the texts of the helper,
# how far away things keep moving, a new enemy that stays in his pose, characters that stay in one piece between two pictures, and the memory where RetroAchievements looks for things.
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
$dir = "temp\scene_$(Get-Date -Format yyyyMMddHHmmss)"
$script:checks = 0; $script:bad = 0
function Check($name, $ok) { $script:checks++; if ($ok) { "ok    $name" } else { "FAIL  $name"; $script:bad++ } }
$script:running = @()
function Start-Run($name, $map, $seconds, $buttons, $settings) {
    while (@($script:running | Where-Object { -not $_.HasExited }).Count -ge 12) { Start-Sleep -Milliseconds 200 }
    New-Item -ItemType Directory -Force "$dir\$name" | Out-Null
    $settings.PK_SPEED = '0'; $settings.PK_SHOT_DIR = "$dir\$name" -replace '\\', '/'
    foreach ($k in $settings.Keys) { Set-Item "Env:$k" $settings[$k] }
    $p = Start-Process build\dev\boot_probe.exe -WindowStyle Hidden -PassThru -RedirectStandardOutput "$dir\$name.log" -ArgumentList 'assets\extracted\files\SLUS_204.78', 'assets\extracted\disc\game.bin', "$dir\card_$name", $seconds, $buttons, $map
    foreach ($k in $settings.Keys) { Remove-Item "Env:$k" }
    $script:running += $p
    $p
}
foreach ($n in 'station', 'hurt') { & "$PSScriptRoot\site_list.ps1" "$dir\judge_$n" }
$enemy = '1450:68:-35:-14'                      # there the first enemy of the game is explained
$corridor = '1720:-6.60:4.09:1.80,1840:20.93:-15.75:12.65,1960:-33.37:-46.19:3.90,2080:31.47:1.09:0.40'      # past several coins, then to where they are seen from afar
$all = @(
    (Start-Run 'figure' 'Wld1Lv1' 50 'start@60' @{ PK_END = '2202'; PK_SHOTS = '2200'; PK_ASPECT = '1.7778'; PK_GO = $enemy; PK_DUMP_RAM = '1500'; PK_POSES = '1' }),
    (Start-Run 'figure_free' 'Wld1Lv1' 50 'start@60' @{ PK_END = '2202'; PK_SHOTS = '2200'; PK_ASPECT = '1.7778'; PK_GO = $enemy; PK_CAMERA = '1500:45:-4:0' }),
    (Start-Run 'held' 'Wld1Lv1' 50 'start@60' @{ PK_SHOTS = '1500'; PK_GO = $enemy; PK_HUD = '1'; PK_END = '3500'; PK_STICK = '1990:100:128:128:128:128:4000' }),
    (Start-Run 'tapped' 'Wld1Lv1' 50 'start@60' @{ PK_SHOTS = '1500'; PK_GO = $enemy; PK_HUD = '1'; PK_END = '2200'; PK_STICK = '1990:40:128:128:128:128:4000' }),
    (Start-Run 'results' 'Wld1Lv1' 50 'start@60' @{ PK_SHOTS = '1500'; PK_GO = '1900:76.87:6.86:10.47'; PK_HUD = '1'; PK_END = '3000'; PK_STICK = '2020:90:128:128:128:128:4000' }),
    (Start-Run 'pieces' 'Wld2Lv2' 50 'bot:11' @{ PK_END = '2700'; PK_SHOTS = '1500'; PK_BETWEEN = '1' }),
    (Start-Run 'target' 'Wld2Lv3' 50 'bot:35' @{ PK_HUD = '1'; PK_END = '1822'; PK_SHOTS = '1820'; PK_MARKS = '1'; PK_CAMERA = '1670:20:1.5:0'; PK_CAMERA_FROM = '1669'; PK_STICK = '1700:150:128:128:128:128:200' }),
    (Start-Run 'target_next' 'Wld2Lv3' 50 'bot:35' @{ PK_END = '1822'; PK_SHOTS = '1820'; PK_MARKS = '1'; PK_CAMERA = '1670:20:1.5:0'; PK_CAMERA_FROM = '1669'; PK_STICK = '1700:150:255:128:128:128:200' }),
    (Start-Run 'station' 'Wld2Lv1' 60 'start@60' @{ PK_JUDGE = "$dir/judge_station" -replace '\\', '/'; PK_GO = '1450:5.32:116.74:-25,2300:-346.45:179.82:58.11'; PK_POKE = '1500:d02d90=f'; PK_END = '2800' }),
    (Start-Run 'hurt' 'ZonMap' 60 'start@60' @{ PK_JUDGE = "$dir/judge_hurt" -replace '\\', '/'; PK_POKE = '1500:cd3d7c=642000,1600:d02e1c=c,1700:d02e58=3f000,1700:d02e5c=1800'; PK_END = '1800' }),
    (Start-Run 'tutorial' 'Wld1Lv1' 60 'start@60' @{ PK_END = '2702'; PK_SHOTS = '2700'; PK_STICKS = '1'; PK_WORDS = 'Enter'; PK_GO = '1450:114:-13:4,1560:0:-1.3:-25'; PK_STICK = '1640:20:128:128:128:0:0' }),
    (Start-Run 'hint' 'Wld1Lv1' 50 'bot:24' @{ PK_END = '1892'; PK_SHOTS = '1890'; PK_STICKS = '1'; PK_POKE = '1500+:b4040c=b03a' }),
    (Start-Run 'film_of_figures' 'ZonMap' 60 'start@60' @{ PK_END = '3400'; PK_SHOTS = '1250'; PK_HUD = '1'; PK_STICK = '1300:80:128:128:128:128:4000' }),
    (Start-Run 'target_l2' 'Wld2Lv3' 50 'bot:35' @{ PK_END = '1822'; PK_TARGET = '1'; PK_CAMERA = '1670:20:1.5:0'; PK_CAMERA_FROM = '1669'; PK_STICK = '1700:150:128:128:128:128:200'; PK_PUSH = '1760:6:-256:1000:1' }),
    (Start-Run 'menu' 'MAP1' 30 'start@60,start@120' @{ PK_END = '702'; PK_SHOTS = '700'; PK_STICKS = '1' }),
    (Start-Run 'near' 'Wld3Lv1' 50 'start@60' @{ PK_END = '1602'; PK_DUMP_RAM = '1600'; PK_DISTANCE = '1' }),
    (Start-Run 'far' 'Wld3Lv1' 50 'start@60' @{ PK_END = '1602'; PK_DUMP_RAM = '1600'; PK_DISTANCE = '4' }),
    (Start-Run 'coins_near' 'Wld1Lv3' 50 'start@60' @{ PK_END = '2182'; PK_DISTANCE = '1'; PK_GO = $corridor; PK_COUNT = '32b03d11eace4d89'; PK_SHOTS = '2181'; PK_CAMERA = '1500:100000:1.5:0' }),
    (Start-Run 'coins_far' 'Wld1Lv3' 50 'start@60' @{ PK_END = '2182'; PK_DISTANCE = '4'; PK_GO = $corridor; PK_COUNT = '32b03d11eace4d89'; PK_SHOTS = '2181'; PK_CAMERA = '1500:100000:1.5:0' }),
    (Start-Run 'coins_all' 'Wld1Lv3' 50 'start@60' @{ PK_END = '2182'; PK_DISTANCE = '0'; PK_GO = $corridor; PK_COUNT = '32b03d11eace4d89'; PK_SHOTS = '2181'; PK_CAMERA = '1500:100000:1.5:0' }),
    (Start-Run 'names' 'Wld1Lv1' 50 'cross@100' @{ PK_END = '900'; PK_VIDEOS = '1' }))
$all | Wait-Process -Timeout 100
foreach ($p in $all) { if (-not $p.HasExited) { $p.Kill() } }
Add-Type -AssemblyName System.Drawing
# share of clearly green points in a part of the picture (fractions)
function Colour($file, $x0, $y0, $x1, $y1, $test) {
    if (-not (Test-Path $file)) { return -1 }
    $b = [Drawing.Bitmap]::FromFile((Resolve-Path $file)); $n = 0; $all = 0
    for ($y = [int]($y0 * $b.Height); $y -lt $y1 * $b.Height; $y += 2) { for ($x = [int]($x0 * $b.Width); $x -lt $x1 * $b.Width; $x += 2) { $all++; if (& $test $b.GetPixel($x, $y)) { $n++ } } }
    $b.Dispose(); 100 * $n / $all
}
$green = { param($c) $c.G -gt 90 -and $c.R -lt 60 -and $c.B -lt 60 }
$a = Colour "$dir\figure\Wld1Lv1_2200.png" 0.5 0 1 0.6 $green; $b = Colour "$dir\figure_free\Wld1Lv1_2200.png" 0.5 0 1 0.6 $green; $left = Colour "$dir\figure_free\Wld1Lv1_2200.png" 0 0 0.45 0.6 $green
Check "the enemy's figure stands in its green sheet ($([math]::Round($a, 1)) %), also when the scene began with the free camera ($([math]::Round($b, 1)) %)" ($a -gt 3 -and [math]::Abs($a - $b) -lt 1.5 -and $left -lt 0.5)
$ram = [IO.File]::ReadAllBytes((Get-ChildItem "$dir\figure\*.ram" | Select-Object -First 1).FullName)
Check 'memory as on the console: level, disc number and data where RetroAchievements looks' ([BitConverter]::ToUInt32($ram, 0xd032d0) -eq 1 -and [Text.Encoding]::ASCII.GetString($ram, 0x360dcc, 13) -eq 'SLUS_204.78;1' -and (Select-String "$dir\figure.log" -Pattern 'fix@00b247d0' -Quiet))
Remove-Item "$dir\figure\*.ram" -Confirm:$false
$hud = @(Select-String "$dir\held.log" -Pattern '^hud on at (\d+), picture (\d+)' | ForEach-Object { , @([int]$_.Matches[0].Groups[1].Value, [int]$_.Matches[0].Groups[2].Value) })
Check "held, the button skips the scene: $(($hud[-1])[1] - 2030) pictures drawn instead of over 1200" ((Select-String "$dir\held.log" -Pattern '^scene: skipped by the player' -Quiet) -and ($hud[-1])[0] -gt 3000 -and ($hud[-1])[1] -lt 2500)
Check 'a short press skips nothing' (-not (Select-String "$dir\tapped.log" -Pattern 'skipped by the player' -Quiet))
$end = Get-Content "$dir\results.log" -Raw
Check 'a skipped end of a level stops at the results, which wait for a button' ($end -match '(?s)scene ends at 2\d\d\d.*scene: skipped by the player' -and $end -notmatch '(?s)skipped by the player.*scene begins')
$kept = [regex]::Match((Get-Content "$dir\pieces.log" -Raw), '(\d+) pieces kept with their body, up to (\d+) pixels away otherwise')
$lists = [regex]::Match((Get-Content "$dir\pieces.log" -Raw), 'lists read with fresh matrices: (\d+), others (\d+)')
Check "bodies and their stiff pieces come from the same moment, as on the console ($($lists.Groups[1].Value) pictures of the level, all of them)" ([int]$lists.Groups[1].Value -gt 1500 -and [int]$lists.Groups[2].Value -lt 1200)       # the others: loading, where nothing moves
Check "head and hands stay on the body in between ($($kept.Groups[1].Value) times, else up to $($kept.Groups[2].Value) pixels away)" ([int]$kept.Groups[1].Value -gt 1000)
$marks = @(foreach ($n in 'target', 'target_next') { @(Select-String "$dir\$n.log" -Pattern '^target marked').Count })
$d = [double]::Parse((python -I tests\picture_compare.py "$dir\target\Wld2Lv3_1820.png" "$dir\target_next\Wld2Lv3_1820.png"), [Globalization.CultureInfo]::InvariantCulture)
Check "with the free camera on, the right stick changes the target held with R2 (the view turns to it: difference $([math]::Round($d, 1)))" ($marks[0] -gt 50 -and $marks[1] -gt 50 -and $d -gt 4)
$blue = { param($c) $c.B -gt 200 -and $c.R -lt 60 -and $c.G -lt 60 }; $red = { param($c) $c.R -gt 200 -and $c.G -lt 60 -and $c.B -lt 60 }
Check 'the first enemy keeps his pose when the scene asks for it again' (@(Select-String "$dir\figure.log" -Pattern "^pose: 'CoolFlame.* in a scene").Count -eq 1)
$aimed = @(Select-String "$dir\target_l2.log" -Pattern '^aimed at (\w+), .* at (\d+)$' | ForEach-Object { , @([int]$_.Matches[0].Groups[2].Value, $_.Matches[0].Groups[1].Value) })
Check 'L2, "next target", changes the target held' (@($aimed | Where-Object { $_[0] -lt 1760 })[-1][1] -ne $aimed[-1][1] -and $aimed[-1][0] -gt 1760)
# a coin 28 units away and an enemy 50 away: the engine's own mark "too far"
$mark = foreach ($n in 'near', 'far') { $m = [IO.File]::ReadAllBytes((Get-ChildItem "$dir\$n\*.ram" | Select-Object -First 1).FullName); foreach ($actor in 0x159de64, 0x155f784) { ($m[[BitConverter]::ToUInt32($m, $actor + 4) + 0x29] -band 0x80) -ne 0 } }
Remove-Item "$dir\near\*.ram", "$dir\far\*.ram" -Confirm:$false
Check "render distance: a far coin stands still as on the console, and moves when it is set higher; an enemy keeps his distance ($($mark -join ' '))" ($mark[0] -and $mark[1] -and -not $mark[2] -and $mark[3])
# the sign of a coin is drawn as triangles of one texture: more coins are seen with a greater distance, in every picture, and effects stay within their 500 places
$coins = foreach ($n in 'coins_near', 'coins_far', 'coins_all') { , @(Select-String "$dir\$n.log" -Pattern '^count at 2(?:1[0-6]0): (\d+) triangles, \d+ points, (\d+) effects' | ForEach-Object { , @([int]$_.Matches[0].Groups[1].Value, [int]$_.Matches[0].Groups[2].Value) }) }
$fewer = @(0..3 | Where-Object { $coins[1][$_][0] -lt $coins[0][$_][0] - 10 -or $coins[2][$_][0] -lt $coins[0][$_][0] - 10 }).Count
Check "render distance: no coin seen on the console is missing when it is set higher ($(($coins | ForEach-Object { ($_ | ForEach-Object { $_[0] }) -join ' ' }) -join ' / '))" ($coins[0].Count -eq 4 -and $coins[2].Count -eq 4 -and $coins[0][0][0] -gt 60 -and $coins[1][0][0] -gt $coins[0][0][0] -and -not $fewer -and ($coins[2] | ForEach-Object { $_[1] } | Measure-Object -Maximum).Maximum -lt 450)
Check 'holding a target is play, not a scene to be skipped' (-not (Select-String "$dir\target.log" -Pattern '^scene begins at 1[5-9]\d\d' -Quiet))
$t = "$dir\tutorial\Wld1Lv1_2700.png"; $h = "$dir\hint\Wld1Lv1_1890.png"
Check 'the first lesson about targets asks for the right stick, above and in the text, and for no other' ((Colour $t 0.5 0.15 0.7 0.3 $blue) -gt 5 -and (Colour $t 0.3 0.75 0.5 0.95 $blue) -gt 0.5 -and (Colour $t 0 0 1 1 $red) -lt 0.02)
$tinted = { param($c) $c.R -gt 40 -and $c.G -lt 12 -and $c.B -lt 12 }          # the menu's letters are light blue
Check 'the menu says that the left stick chooses' ((Colour "$dir\menu\MAP1_700.png" 0 0.85 0.3 1 $tinted) -gt 1 -and (Colour "$dir\menu\MAP1_700.png" 0 0.85 1 1 $blue) -lt 0.02)
Check 'where the small robot is driven, the left stick is shown' ((Colour $h 0.5 0.2 0.7 0.4 $red) -gt 5 -and (Colour $h 0 0 1 1 $blue) -lt 0.02)
$f = Get-Content "$dir\film_of_figures.log" -Raw
Check 'the entrance of Zondag, a film of the engine''s own figures, is skipped too, and the fight begins' ($f -match '(?s)hud on at 2\d\d\d, picture 1\d\d\d.*scene: skipped by the player')
$f = Get-Content "$dir\names.log" -Raw
Check 'one short press ends the makers'' names, and only the first film' ($f -match "LOGOS\.PSS' track 0, \d\d pictures[^\n]*stopped by the player" -and $f -match "PKLOGO\.PSS' track 0, 271 pictures, \d+ late, 0 errors\s")
$s = Get-Content "$dir\station.log" -Raw; $h = Get-Content "$dir\hurt.log" -Raw
Check 'Canyon finished with a teleport station: the level counts, "without a station" does not' ($s -match 'unlocked 504192 ' -and $s -notmatch 'unlocked 540219 ')
Check 'Zondag beaten after losing health: the fight counts, "without damage" does not' ($h -match 'unlocked 504200 ' -and $h -notmatch 'unlocked 522123 ')
Check 'the seven about abilities unlock by the right marks' (@([regex]::Matches($h, 'unlocked 5061(08|09|10|11|12|13|14) ')).Count -eq 7)
Check 'nothing stopped' (@(Select-String "$dir\*.log" -Pattern '^CRASH|^STOP: (?!time limit)').Count -eq 0)
"$script:checks checks, $script:bad failures; pictures in $dir"
exit $script:bad
