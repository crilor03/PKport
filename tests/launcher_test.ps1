# The launcher's pages, driven without a window through its own mouse and keyboard code, in folders made for this
# test: mods, saves, settings, installation from the disc image, and PLAY. PLAY opens the real game for a few seconds
# (-NoGame leaves that out). The project's own settings, mods and saves are not touched.
param([switch]$NoGame, [string]$Sample = '')
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
$dir = "temp\launcher_$(Get-Date -Format yyyyMMddHHmmss)"
$u = New-Object Text.UTF8Encoding $false
$script:checks = 0; $script:bad = 0
function Check($name, $ok) { $script:checks++; if ($ok) { "ok    $name" } else { "FAIL  $name"; $script:bad++ } }
function New-Root($name, [switch]$Data, [switch]$NoArt) {
    $r = "$root\$dir\$name"
    foreach ($d in 'config', 'mods', 'saves', 'logs', 'assets\extracted\disc', 'assets\extracted\files', 'assets\processed\launcher') { New-Item -ItemType Directory -Force "$r\$d" | Out-Null }
    if ($Data) { foreach ($f in 'assets\extracted\disc\game.bin', 'assets\extracted\files\SLUS_204.78') { New-Item -ItemType HardLink -Path "$r\$f" -Target "$root\$f" | Out-Null } }
    if (-not $NoArt -and (Test-Path assets\processed\launcher)) { Copy-Item assets\processed\launcher\*.png "$r\assets\processed\launcher" }
    [IO.File]::WriteAllText("$r\config\game.ini", "language = en`n", $u)
    $r
}
function Start-Launcher($exe, $r, $name, $lines) {
    [IO.File]::WriteAllText("$root\$dir\$name.txt", ($lines -join "`n"), $u)
    Start-Process $exe -PassThru -WindowStyle Hidden -RedirectStandardOutput "$dir\$name.log" -ArgumentList '--root', "`"$r`"", '--test', "$dir\$name.txt"
}
New-Item -ItemType Directory -Force $dir | Out-Null
$launcher = "$root\build\dev\pk_launcher_dev.exe"

# --- mods made for the test
$png = [Convert]::FromBase64String('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==')
function New-Mod($id, $json, $file = '29fba4b70000000a.png') {
    New-Item -ItemType Directory -Force "$dir\make\$id\textures" | Out-Null
    [IO.File]::WriteAllText("$root\$dir\make\$id\mod.json", $json, $u)
    [IO.File]::WriteAllBytes("$root\$dir\make\$id\textures\$file", $png)
}
New-Mod 'blue-ring' '{"id":"blue-ring","name":"Blue ring","version":"1.0","author":"Test","description":"Paints the ring of the menu.","game":"SLUS-20478 1.00","options":[{"id":"tone","name":"Tone","choices":[{"id":"light","name":"Light"},{"id":"dark","name":"Dark","folder":"dark"}]}]}'
New-Item -ItemType Directory -Force "$dir\make\blue-ring\dark\textures" | Out-Null
[IO.File]::WriteAllBytes("$root\$dir\make\blue-ring\dark\textures\29fba4b70000000a.png", $png)
New-Mod 'big-pack' '{"id":"big-pack","name":"Big pack","version":"2.1","author":"Test","description":"Many pictures."}'
New-Mod 'add-on' '{"id":"add-on","name":"Add-on","version":"1.0","dependencies":[{"id":"big-pack","version":"2.0"}],"conflicts":["blue-ring"]}' 'aaaaaaaaaaaaaaaa.png'
foreach ($z in 'blue-ring', 'big-pack', 'add-on') { & "$env:SystemRoot\System32\tar.exe" -a -cf "$dir\$z.zip" -C "$dir\make" $z }
[IO.File]::WriteAllText("$root\$dir\not-a-mod.zip", 'nothing', $u)
$m = New-Root 'mods' -Data
$p1 = Start-Launcher $launcher $m 'mods' @(
    'click nav:mods', 'see NO MODS YET', "shot $dir/mods_empty.png",
    "mod $dir/not-a-mod.zip", 'wait could not be opened', 'click dialog0',
    "mod $dir/big-pack.zip", "wait 'Big pack' 2.1 is installed", "mod $dir/blue-ring.zip", "wait 'Blue ring' 1.0 is installed", "mod $dir/add-on.zip", "wait 'Add-on' 1.0 is installed",
    'click mod:big-pack:on', 'click mod:blue-ring:on', 'click mod:blue-ring', 'see is replaced by: Big pack',
    'click mod:blue-ring:up', 'click mod:blue-ring', 'see this one wins', 'click option:tone>', 'see Dark', "shot $dir/mods.png",
    'click mod:add-on:on', 'click mod:add-on', "see Cannot be used together with 'Blue ring'", 'see Left out: see why', "shot $dir/mods_conflict.png",
    'click play', 'see Some mods will be left out', "shot $dir/play_mods.png", 'click dialog2',
    'forget', "mod $dir/big-pack.zip", 'wait is already installed', 'click dialog1', 'forget', "mod $dir/big-pack.zip", 'wait is already installed', 'click dialog0', "wait 'Big pack' 2.1 is installed",
    'click mod:add-on', 'click mod:remove', 'see Remove this mod?', 'click dialog1', 'see Add-on', 'click mod:remove', 'click dialog0', "see 'Add-on' was removed",
    'click nav:home', 'wait 2 mods in use')

# --- saves: a card made by the game itself
$s = New-Root 'saves' -Data
if ($Sample) { New-Item -ItemType Directory -Force "$s\saves\memcard1" | Out-Null; Copy-Item $Sample "$s\saves\memcard1" -Recurse }
$with = @('click nav:saves', 'see NEW CARD')
if ($Sample) { $with += @('see A--', 'see Level 1-4', 'see 60/60', "shot $dir/saves.png", 'click card:backup', 'see a backup was made', 'see 1 game',
    "export $dir/out.zip", 'wait exported to out.zip', "import $dir/out.zip", 'wait imported as a new card', 'see PK 2',
    'click card:memcard1', 'click backup:0:restore', 'see Restore this backup?', "shot $dir/restore.png", 'click dialog0', 'see is back in place',
    'click card:delete', 'see A backup stays', 'click dialog1', 'click card:memcard2', 'blocked nothing', 'click card:use', 'see The next game starts with this card', 'blocked card:use',
    'click card:delete', 'click dialog0', 'see a copy stays in saves/backups/memcard2') }
$with += @("import $dir/not-a-mod.zip", 'wait The save was not imported', 'click dialog0',
    'click saves:new', 'key Backspace', 'key Backspace', 'key Backspace', 'key Backspace', 'type Prova è', "shot $dir/new_card.png", 'key Return', 'see Prova è', 'click card:rename', 'type  2', 'click dialog0', 'see Prova è 2')
$p2 = Start-Launcher $launcher $s 'saves' $with

# --- settings, achievements, first page, other sizes and Italian
$g = New-Root 'settings' -Data
[IO.File]::WriteAllText("$g\config\achievements.json", '{"own":[{"id":1,"when":1790000000,"progress":"","percent":0},{"id":2,"when":1790000100,"progress":"","percent":0}],"site":[]}', $u)
$p3 = Start-Launcher $launcher $g 'settings' @(
    'see DID YOU KNOW?', 'click fact>', "shot $dir/home.png",
    'click nav:achievements', 'see Out of the Observatory', "shot $dir/achievements.png", 'click ra:connect', 'see LOG IN', 'blocked ra:login', 'click ra:back', 'see 2 of 33',
    'click nav:settings', 'blocked settings:apply', 'click set0:fullscreen>', 'see Full screen, borderless', 'blocked set0:size>', 'click set0:frame_rate>', 'click set0:vsync', "shot $dir/settings.png", 'click set0:button_prompts>', 'see Xbox controller', "shot $dir/settings2.png",
    'click nav:home', 'see Keep the changes?', 'click dialog2', 'see SETTINGS', 'quit no', 'click dialog2', 'click settings:apply', 'see Settings saved.',
    'click tab:1', 'click set1:texture_filter>', 'click set1:view_distance>', 'see No limit', 'click set1:sharp_signs', 'click set1:tv_softness', "shot $dir/graphics.png", 'click tab:7', 'see The game may break', 'click set7:camera', 'click set7:camera_invert', "shot $dir/camera.png", 'click tab:2', 'at set2:volume_music 0.5', 'see 50%', 'click set2:audio_device>', "shot $dir/sound.png",
    'click tab:3', 'click set3:key_cross', "shot $dir/press.png", 'key F', 'see changed places', "shot $dir/keys.png", 'see Next target', 'see Back, cancel', 'hide L3', 'click set3:key_l2', 'key Escape', 'forget', 'click set3:key_l2', 'key Z', 'hide changed places', 'click tab:4', 'click set4:mouse_invert', 'see Fire, action', 'see Look around', 'click set4:mouse_right>', "shot $dir/mouse.png", 'click tab:5', 'see 15%', 'click set5:pad_cross', 'pad b', 'click set5:rumble', "shot $dir/controller.png",
    'click settings:apply', 'click set5:rumble', 'click settings:cancel', 'blocked settings:cancel',
    'click tab:6', 'see 2 unlocked', 'click set6:erase', 'see Erase all achievement data?', "shot $dir/erase.png", 'click dialog1', 'see 2 unlocked', 'click set6:erase', 'click dialog0', 'see All achievements are locked again.', 'see 0 unlocked', 'blocked set6:erase',
    'click set6:language>', 'see IMPOSTAZIONI', 'click settings:apply', "shot $dir/generale.png",
    'click nav:home', 'see LO SAPEVI?', 'see GIOCA', "shot $dir/home_it.png", 'click nav:saves', 'see SALVATAGGI', "shot $dir/saves_it.png", 'click nav:mods', 'see ANCORA NESSUN MOD',
    'size 1920 1200', "shot $dir/big.png", 'size 2560 1080', 'click nav:home', "shot $dir/wide.png", 'size 800 600', 'click nav:settings', "shot $dir/small.png", 'size 1280 720',
    'click nav:home', 'key Down', 'key Right', "shot $dir/by_keys.png", 'quit yes')

# --- a launcher without the game's program, and with a program that ends at once
New-Item -ItemType Directory -Force "$dir\alone", "$dir\broken" | Out-Null
foreach ($d in 'alone', 'broken') { Copy-Item $launcher, build\dev\SDL3.dll "$dir\$d" }
Copy-Item build\dev\core_test.exe "$dir\broken\PKGame.exe"
$b = New-Root 'missing' -Data
$p4 = Start-Launcher "$root\$dir\alone\pk_launcher_dev.exe" $b 'alone' @('click play', "wait program is missing", "shot $dir/no_program.png", 'click dialog0')
$b2 = New-Root 'broken' -Data
$p5 = Start-Launcher "$root\$dir\broken\pk_launcher_dev.exe" $b2 'ends' @('click play', 'wait The game ended unexpectedly', "shot $dir/ended.png", 'click dialog1', 'see PLAY')

# --- installation from the disc image (only read), a wrong file, then PLAY
$i = New-Root ('install ' + [char]0xE8 + ' prova') -NoArt       # a name with a space and an accent
New-Item -ItemType Directory -Force "$i\tools\mame" | Out-Null
New-Item -ItemType HardLink -Path "$i\tools\mame\chdman.exe" -Target "$root\tools\mame\chdman.exe" | Out-Null
$chd = (Get-ChildItem $root -Filter *.chd | Select-Object -First 1).FullName
[IO.File]::WriteAllText("$root\$dir\wrong.chd", 'this is not a disc', $u)
$steps = @('see INSTALL THE GAME', 'blocked play', "shot $dir/install.png", "disc $dir/wrong.chd", 'wait is damaged or is not a CHD file', 'click dialog0', "disc $chd", 'pause 2500', "shot $dir/installing.png", 'wait The game is ready.', 'wait Preparing the pictures', 'wait pictures made: 14', "shot $dir/ready.png")
$other = [bool](Get-Process PKGame, pk_game_dev -ErrorAction SilentlyContinue)
if (-not $NoGame -and -not $other) { $steps += @('click nav:settings', 'click set0:size>', 'click tab:1', 'click set1:texture_filter>', 'click set1:tv_softness', 'click tab:2', 'click set2:audio_device>', 'click settings:apply',
    'click nav:saves', 'click saves:new', 'click dialog0', 'click saves:new', 'click dialog0', 'click card:use', "mod $dir/blue-ring.zip", 'wait is installed', 'click nav:mods', 'click mod:blue-ring:on', 'click play', 'wait The game is running', "shot $dir/running.png", 'blocked play', 'click stop', 'see Stop the game?', "shot $dir/stop.png", 'click dialog1', 'see The game is running', 'click stop', 'click dialog0', 'wait Welcome back.', 'see PLAY', 'blocked stop') }
$before = Get-Item $chd
$p6 = Start-Launcher $launcher $i 'install' $steps

$all = $p1, $p2, $p3, $p4, $p5, $p6
$all | ForEach-Object { $null = $_.Handle }
$all | Wait-Process -Timeout 240 -ErrorAction SilentlyContinue
$n = 0
foreach ($name in 'mods', 'saves', 'settings', 'alone', 'ends', 'install') {
    if (-not $all[$n].HasExited) { $all[$n].Kill() }
    $log = @(Get-Content "$dir\$name.log" -Encoding utf8)
    $log | Where-Object { $_ -like 'FAIL*' } | Select-Object -First 6
    Check "launcher, $name ($(@($log | Where-Object { $_ -like 'ok *' }).Count) steps)" ($log[-1] -eq '0 failures')
    $n++
}
# What the pages left on the disk.
$list = (Get-Content "$m\config\mods.json" -Raw | ConvertFrom-Json).mods
Check 'order, switches and options of the mods are kept' ((($list | ForEach-Object { $_.id }) -join ',') -eq 'blue-ring,big-pack' -and $list[0].enabled -and $list[1].enabled -and $list[0].options.tone -eq 'dark' -and -not (Test-Path "$m\mods\add-on"))
$ini = Get-Content "$g\config\game.ini" -Raw
Check 'the achievements were erased, after asking' (-not (Test-Path "$g\config\achievements.json"))
Check 'settings are written' (@('fullscreen = 1', 'view_distance = 0', 'sharp_signs = 0', 'key_l2 = Z', 'key_l3 = 2', 'frame_rate = 60', 'vsync = 0', 'texture_filter = sharp', 'tv_softness = 1', 'button_prompts = xbox', 'camera = free', 'camera_invert = 1', 'volume_music = 0.5', 'key_cross = F', 'key_square = Space', 'pad_cross = b', 'pad_circle = a', 'rumble = 0', 'mouse_invert = 1', 'mouse_right = circle', 'language = it') | Where-Object { $ini -notmatch "(?m)^$([regex]::Escape($_))\s*$" }).Count.Equals(0)
if ($Sample) { Check 'the deleted card has a backup and the first one is still there' ((Test-Path "$s\saves\backups\memcard2\*\BASLUS-20478pksave") -and (Test-Path "$s\saves\memcard1\BASLUS-20478pksave")) }
$same = (Get-FileHash "$i\assets\extracted\disc\game.bin").Hash -eq (Get-FileHash assets\extracted\disc\game.bin).Hash
Check 'the installed data is the same as in the project' $same
if (-not $NoGame -and -not $other) {
    $log = Get-Content "$i\logs\game.log" -Raw -Encoding utf8
    $want = Get-Content "$i\config\game.ini" -Encoding utf8
    $value = { param($k) ($want | Where-Object { $_ -like "$k = *" }) -replace '^[^=]*= ', '' }
    Check 'the game uses the window, sound device, card and mod chosen in the launcher' ($log.Contains("window $(& $value 'window_width')x$(& $value 'window_height')") -and (& $value 'window_height') -ne '720' -and (& $value 'texture_filter') -eq 'sharp' -and $log.Contains('wanted, lines mixed') -and
        (& $value 'audio_device') -ne 'auto' -and $log.Contains("sound: device $(& $value 'audio_device')") -and (& $value 'save_card') -eq 'memcard2' -and $log.Contains("save: card '$(& $value 'save_card')'") -and $log.Contains("mod: 'blue-ring' 1.0 is on"))
}
$now = Get-Item $chd
Check 'the disc image was not changed' ($now.Length -eq $before.Length -and $now.LastWriteTimeUtc -eq $before.LastWriteTimeUtc)
if ($other) { 'note  PLAY was not tried: the game is already open' }
foreach ($r in $m, $s, $g, $b, $b2, $i) { Remove-Item "$r\assets\extracted\disc\game.bin" -Confirm:$false -ErrorAction SilentlyContinue }      # links and the copy made by this test
"$script:checks checks, $script:bad failures; pictures in $dir"
exit [int]($script:bad -gt 0)
