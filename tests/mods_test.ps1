# Mods inside the running game: a changed level file, a texture, all sounds of the menu and its music.
# First run: the game writes its originals to a folder. Second run: a mod made from them is on. About 40 seconds.
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
$dir = "temp\mods_$(Get-Date -Format yyyyMMddHHmmss)"
foreach ($d in 'mods', 'config', 'saves') { New-Item -ItemType Directory -Force "$dir\$d" | Out-Null }
$failed = 0; $count = 0
function Check($name, $ok) { $script:count++; if ($ok) { "ok    $name" } else { "FAIL  $name"; $script:failed++ } }
function Start-Game($name, $dump) {
    $env:PK_SPEED = '0'; $env:PK_MODS = $dir -replace '\\', '/'; $env:PK_SHOTS = '1150'; $env:PK_DUMP_RAM = '1150'; $env:PK_SHOT_DIR = "$dir/$name" -replace '\\', '/'; $env:PK_WAV = "$dir/$name/sound.raw"
    if ($dump) { $env:PK_DUMP = '1' }
    New-Item -ItemType Directory -Force "$dir\$name" | Out-Null
    $p = Start-Process 'build\dev\boot_probe.exe' -WindowStyle Hidden -PassThru -RedirectStandardOutput "$dir\$name.log" -ArgumentList `
        'assets\extracted\files\SLUS_204.78', 'assets\extracted\disc\game.bin', "$dir\card_$name", 14, 'start@60,start@120,start@700,cross@760', 'MAP1'
    foreach ($v in 'PK_SPEED', 'PK_MODS', 'PK_SHOTS', 'PK_SHOT_DIR', 'PK_WAV', 'PK_DUMP', 'PK_DUMP_RAM') { Remove-Item "Env:$v" -ErrorAction SilentlyContinue }
    $p | Wait-Process -Timeout 50
}
Start-Game 'plain' $true
$dump = "$dir\cache\dump"
$plain = [IO.File]::ReadAllText("$root\$dir\plain.log")
$music = [regex]::Match($plain, 'music: ([0-9a-f]{16})').Groups[1].Value
Check 'the game writes its textures and sounds for modders' ((Get-ChildItem "$dump\textures").Count -gt 10 -and (Get-ChildItem "$dump\sounds").Count -gt 10 -and $music)

# the mod
$mod = "$dir\mods\test"
foreach ($d in 'files\GAMEBIN', 'textures', 'sounds', 'music') { New-Item -ItemType Directory -Force "$mod\$d" | Out-Null }
[IO.File]::WriteAllText("$root\$mod\mod.json", '{"id":"test","name":"Test","version":"1.0"}')
[IO.File]::WriteAllText("$root\$dir\config\mods.json", '{"mods":[{"id":"test","enabled":true}]}')
$latin = [Text.Encoding]::GetEncoding(28591)
$text = $latin.GetString([IO.File]::ReadAllBytes("$root\assets\extracted\files\GAMEBIN\FIX.LVL"))
[IO.File]::WriteAllBytes("$root\$mod\files\GAMEBIN\FIX.LVL", $latin.GetBytes($text.Replace('New Game', 'Mod Game') + ('x' * 5000)))      # longer than the original, too
Add-Type -AssemblyName System.Drawing
$ring = Get-ChildItem "$dump\textures" -Filter '29fba4b7*' | Select-Object -First 1
$b = New-Object Drawing.Bitmap 256, 256                     # another size than the original on purpose
$g = [Drawing.Graphics]::FromImage($b); $g.Clear([Drawing.Color]::FromArgb(255, 255, 0, 200)); $g.Dispose()
if ($ring) { $b.Save("$root\$mod\textures\$($ring.Name)") }
$b.Dispose()
$rate = 11025; $samples = $rate * 2                          # a 440 Hz tone, mono, 8 bits
$m = New-Object IO.MemoryStream; $w = New-Object IO.BinaryWriter $m
$w.Write($latin.GetBytes('RIFF')); $w.Write([int](36 + $samples)); $w.Write($latin.GetBytes('WAVEfmt ')); $w.Write(16); $w.Write([int16]1); $w.Write([int16]1)
$w.Write($rate); $w.Write($rate); $w.Write([int16]1); $w.Write([int16]8); $w.Write($latin.GetBytes('data')); $w.Write([int]$samples)
for ($i = 0; $i -lt $samples; $i++) { $w.Write([byte](128 + [int](60 * [Math]::Sin(2 * [Math]::PI * 440 * $i / $rate)))) }
[IO.File]::WriteAllBytes("$root\$mod\music\$music.wav", $m.ToArray())
$silent = $m.ToArray(); for ($i = 44; $i -lt $silent.Length; $i++) { $silent[$i] = 128 }
Get-ChildItem "$dump\sounds" | ForEach-Object { [IO.File]::WriteAllBytes("$root\$mod\sounds\$($_.Name)", $silent) }

Start-Game 'modded' $false
$log = [IO.File]::ReadAllText("$root\$dir\modded.log")
Check 'the game ran to the end' ($log.Contains('STOP: time limit reached'))
$memory = $latin.GetString([IO.File]::ReadAllBytes("$root\$dir\modded\MAP1_1150.ram"))
Check 'the level file came from the mod' ($log.Contains("mod: files/GAMEBIN/FIX.LVL from 'test'") -and $memory.Contains('Mod Game') -and -not $memory.Contains('New Game'))
Check 'the texture came from the mod' ($ring -and $log.Contains("mod: textures/$($ring.BaseName) from 'test'"))
Check 'sounds and music came from the mod' ($log -match "mod: sounds/[0-9a-f]+ from 'test'" -and $log.Contains("mod: music/$music from 'test'"))
$a = [Drawing.Bitmap]::FromFile("$root\$dir\plain\MAP1_1150.png"); $b = [Drawing.Bitmap]::FromFile("$root\$dir\modded\MAP1_1150.png")
$pink = 0; for ($y = 0; $y -lt $b.Height; $y += 8) { for ($x = 0; $x -lt $b.Width; $x += 8) { $c = $b.GetPixel($x, $y); if ($c.R -gt 200 -and $c.G -lt 60 -and $c.B -gt 140) { $pink++ } } }
$a.Dispose(); $b.Dispose()
Check "the texture is on the screen ($pink points)" ($pink -gt 200)
# loudness of the tone against the rest, over the last seconds
$raw = [IO.File]::ReadAllBytes("$root\$dir\modded\sound.raw"); $n = 24000; $start = $raw.Length - 4 * $n - 4 * 48000
$re = 0.0; $im = 0.0; $power = 0.0
for ($i = 0; $i -lt $n; $i += 3) { $v = [BitConverter]::ToInt16($raw, $start + 4 * $i); $t = 2 * [Math]::PI * 440 * $i / 48000; $re += $v * [Math]::Cos($t); $im += $v * [Math]::Sin($t); $power += $v * $v }
$share = if ($power -gt 0) { 2 * ($re * $re + $im * $im) / ($n / 3) / $power } else { 0 }
Check ("the music of the mod is heard ({0:p0} of the sound)" -f $share) ($share -gt 0.8)
"$count checks, $failed failures"
exit $failed
