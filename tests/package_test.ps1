# The finished package, as someone else would meet it: unpacked in a new folder whose name has spaces and accents,
# started, the game installed from the disc image, played for a moment, closed. Then the programs in dist.
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
$script:bad = 0; $script:n = 0
function Check($name, $ok) { $script:n++; if ($ok) { "ok    $name" } else { "FAIL  $name"; $script:bad++ } }
$zip = Get-ChildItem dist -Filter 'PK-Port-*-portable.zip' | Select-Object -Last 1
$dir = "$root\temp\package_test_$(Get-Date -Format yyyyMMddHHmmss)\Giochi " + [char]0xE8 + ' prove'
New-Item -ItemType Directory -Force $dir | Out-Null
& "$env:SystemRoot\System32\tar.exe" -xf $zip.FullName -C $dir
$p = (Get-ChildItem $dir -Directory | Select-Object -First 1).FullName
$files = Get-ChildItem $p -Recurse -File
$mb = [math]::Round(($files | Measure-Object Length -Sum).Sum / 1MB, 1)
Check "the package has what it needs ($($files.Count) files, $mb MB)" (-not ('PK Launcher.exe', 'PKGame.exe', 'SDL3.dll', 'tools\mame\chdman.exe', 'config\game.ini', 'mods\README.txt', 'docs\README.md', 'docs\VALIDATION.md', 'licenses\SDL3.txt', 'licenses\rcheevos.txt', 'licenses\MAME chdman.txt', 'READ ME FIRST.txt' | Where-Object { -not (Test-Path "$p\$_") }))
$own = @{}
Get-ChildItem assets\extracted\files -Recurse -File | ForEach-Object { $own[(Get-FileHash $_.FullName -Algorithm MD5).Hash] = 1 }
Check 'no file of the disc is inside, and no picture' (-not ($files | Where-Object { $own.ContainsKey((Get-FileHash $_.FullName -Algorithm MD5).Hash) -or $_.Extension -in '.png', '.wav', '.token' }))
$program = Get-ChildItem assets\extracted\files -Filter 'SLUS_204.78' | ForEach-Object { [IO.File]::ReadAllBytes($_.FullName) }
$game = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes("$p\PKGame.exe"))
$latin = [Text.Encoding]::GetEncoding(28591)
$shared = 0
for ($o = 0x1000; $o + 4096 -lt $program.Length; $o += 65536) { $piece = $latin.GetString($program, $o, 256); if (($piece.ToCharArray() | Select-Object -Unique).Count -gt 40 -and $game.Contains($piece)) { $shared++ } }
Check 'the game''s original program is not inside PKGame.exe' ($shared -eq 0)
# the largest picture of an icon file, as it lies inside a program
function Find-Icon($program, $icon) { $b = [IO.File]::ReadAllBytes($icon); $best = 0, 0; for ($i = 0; $i -lt [BitConverter]::ToUInt16($b, 4); $i++) { $n = [BitConverter]::ToInt32($b, 14 + 16 * $i); if ($n -gt $best[0]) { $best = $n, [BitConverter]::ToInt32($b, 18 + 16 * $i) } }; $program.Contains($latin.GetString($b, $best[1], $best[0])) }
$own_icon = foreach ($f in 'PKGame.exe', 'PK Launcher.exe') { $x = $latin.GetString([IO.File]::ReadAllBytes("$p\$f")); (Find-Icon $x src\pk.ico) -and (-not (Test-Path build\pk.ico) -or -not (Find-Icon $x build\pk.ico)) }
Check 'the programs in the package have the project''s own icon, not the game''s medallion' ($own_icon -notcontains $false)
$chd = Get-ChildItem $root -Filter *.chd | Select-Object -First 1
$before = $chd.LastWriteTimeUtc
$open = [bool](Get-Process PKGame, pk_game_dev -ErrorAction SilentlyContinue)
$lines = @('see INSTALL', 'blocked play', "disc $($chd.FullName)", 'wait The game is ready.', 'wait pictures made: 14', "shot $root\temp\report\release_home.png",
    'click nav:achievements', 'see Out of the Observatory', 'click ra:connect', 'see LOG IN', 'click ra:back', 'click nav:mods', 'see NO MODS YET', 'click nav:saves', 'click nav:settings', 'click nav:home')
if (-not $open) { $lines += 'click play', 'wait The game is running', 'pause 6000', 'skip', 'pause 1500', 'skip', 'pause 3000', 'start', 'pause 3000', 'start', 'pause 12000', 'close', 'wait Welcome back.', 'click nav:saves', 'see PK' }
New-Item -ItemType Directory -Force temp\report | Out-Null
$ini = "$p\config\game.ini"
[IO.File]::WriteAllText($ini, ([IO.File]::ReadAllText($ini) -replace '(?m)^language = \w+', 'language = en' -replace '(?m)^volume_master = \S+', 'volume_master = 0'))
[IO.File]::WriteAllText("$dir\script.txt", ($lines -join "`n"), (New-Object Text.UTF8Encoding $false))
$l = Start-Process "$p\PK Launcher.exe" -PassThru -WindowStyle Hidden -RedirectStandardOutput "$dir\launcher.log" -ArgumentList '--test', "`"$dir\script.txt`""
$null = $l.Handle
if (-not $l.WaitForExit(170000)) { $l.Kill() }
$log = @(Get-Content "$dir\launcher.log" -Encoding utf8)
$log | Where-Object { $_ -like 'FAIL*' }
Check "PK Launcher.exe installs, starts and closes PKGame.exe ($(@($log | Where-Object { $_ -like 'ok *' }).Count) steps)" ($log[-1] -eq '0 failures')
if ($open) { 'note  PLAY was not tried: the game is already open' } else { $t = Get-Content "$p\logs\game.log" -Raw; Check 'the game ran without errors, up to its menu' ($t.Contains('closed by the player') -and $t -cnotmatch 'STOP|had to stop' -and $t -match 'load area : GAMEBIN.MAP1') }
Check 'the disc image was only read' ((Get-Item $chd.FullName).LastWriteTimeUtc -eq $before)
# the real window, from dist: uses the data of the project folder
$w = Start-Process "$root\dist\PK Launcher.exe" -PassThru
$end = (Get-Date).AddSeconds(20)
while (-not $w.MainWindowHandle -and (Get-Date) -lt $end) { Start-Sleep -Milliseconds 100; $w.Refresh() }
Start-Sleep 1
Check 'the launcher in dist opens its window and closes' ($w.MainWindowTitle -eq 'PK Launcher' -and $w.CloseMainWindow() -and $w.WaitForExit(5000) -and $w.ExitCode -eq 0)
[IO.File]::WriteAllText("$dir\dist.txt", "see PK: Out of the Shadows`nshot $root\temp\report\release_dist.png", (New-Object Text.UTF8Encoding $false))
$w = Start-Process "$root\dist\PK Launcher.exe" -PassThru -WindowStyle Hidden -RedirectStandardOutput "$dir\dist.log" -ArgumentList '--test', "`"$dir\dist.txt`""
[void]$w.WaitForExit(30000)
Check 'the launcher in dist finds the installed game' ((Get-Content "$dir\dist.log" -Tail 1) -eq '0 failures')
$v = (Get-Item "$root\dist\PK Launcher.exe").VersionInfo
Check "version $($v.ProductVersion), $($v.FileDescription)" ($v.ProductVersion -eq [regex]::Match([IO.File]::ReadAllText("$root\engine\core\core.h"), 'kEngineVersion = "([^"]+)"').Groups[1].Value -and (Get-Item "$root\dist\PKGame.exe").VersionInfo.FileDescription -like 'PK*')
Remove-Item "$p\assets\extracted\disc\game.bin" -Confirm:$false -ErrorAction SilentlyContinue       # the copy made by this test
"$script:n checks, $script:bad failures"
exit $script:bad
