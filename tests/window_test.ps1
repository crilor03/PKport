# The game's own window at 120 pictures per second, about 25 seconds: the loading screen does not flicker, and the
# buttons shown in the menu change from one picture to the next with what the player uses.
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
$dir = "$root\temp\window_$(Get-Date -Format yyyyMMddHHmmss)"
$u = New-Object Text.UTF8Encoding $false
$script:checks = 0; $script:bad = 0
function Check($name, $ok) { $script:checks++; if ($ok) { "ok    $name" } else { "FAIL  $name"; $script:bad++ } }
if (Get-Process PKGame, pk_game_dev -ErrorAction SilentlyContinue) { 'note  not tried: the game is already open'; '0 checks, 0 failures'; exit 0 }
$r = "$dir\root"
foreach ($d in 'config', 'mods', 'saves', 'logs', 'assets\extracted\disc', 'assets\extracted\files', 'assets\processed\launcher') { New-Item -ItemType Directory -Force "$r\$d" | Out-Null }
foreach ($f in 'assets\extracted\disc\game.bin', 'assets\extracted\files\SLUS_204.78') { New-Item -ItemType HardLink -Path "$r\$f" -Target "$root\$f" | Out-Null }
[IO.File]::WriteAllText("$r\config\game.ini", "language = en`nvolume_master = 0`nwindow_width = 1280`nwindow_height = 720`nframe_rate = 120`nvideos = 0`nachievements = 0`ncamera = free`n", $u)
$loading = 150..158 + 240..248
$menu = 1000, 1010, 1020, 1030
$env:PK_TEST_USE = '60:start,120:start,990:key,1005:pad,1015:key,1025:pad,1040:click,1050:lock=170,1075:move=12,1140:move=-12,1215:esc'
$env:PK_PHOTOS = ($loading + $menu + 1240) -join ','
$env:PK_PHOTO_DIR = $env:PK_PROMPTS = $dir -replace '\\', '/'
$p = Start-Process build\dev\pk_game_dev.exe -ArgumentList "`"$r`"" -PassThru
$null = $p.Handle
foreach ($k in 'PK_TEST_USE', 'PK_PHOTOS', 'PK_PHOTO_DIR', 'PK_PROMPTS') { Remove-Item "Env:$k" }
$end = (Get-Date).AddSeconds(50)
while (-not (Test-Path "$dir\1240.png") -and (Get-Date) -lt $end -and -not $p.HasExited) { Start-Sleep -Milliseconds 200 }
Start-Sleep -Milliseconds 500
[void]$p.CloseMainWindow()
Check 'the window closes when asked' ($p.WaitForExit(8000) -and $p.ExitCode -eq 0)
if (-not $p.HasExited) { $p.Kill() }
Add-Type -AssemblyName System.Drawing
function Light($file, $x, $y, $w, $h) {
    if (-not (Test-Path $file)) { return -1 }
    $b = [Drawing.Bitmap]::FromFile($file); $n = 0; $s = 0
    for ($j = $y; $j -lt $y + $h; $j += 6) { for ($i = $x; $i -lt $x + $w; $i += 6) { $c = $b.GetPixel($i, $j); $s += $c.R + $c.G + $c.B; $n++ } }
    $b.Dispose(); $s / $n / 3
}
# upper left part of the picture: only the background of the loading screen is there
$seen = @($loading | ForEach-Object { Light "$dir\$_.png" 200 40 200 120 } | Where-Object { $_ -ge 0 })
$range = $seen | Measure-Object -Minimum -Maximum
Check "loading screen: background always there ($($seen.Count) pictures, light $([math]::Round($range.Minimum, 1)) to $([math]::Round($range.Maximum, 1)))" ($seen.Count -ge 6 -and $range.Minimum -gt 3 -and $range.Maximum - $range.Minimum -lt 1.5)
$h = @($menu | ForEach-Object { if (Test-Path "$dir\$_.png") { (Get-FileHash "$dir\$_.png").Hash } })
# the line at the bottom of the menu: "select" and "button confirm" with their pictures
function Different($a, $b) {
    $p = [Drawing.Bitmap]::FromFile("$dir\$a.png"); $q = [Drawing.Bitmap]::FromFile("$dir\$b.png"); $n = 0
    foreach ($place in @(204, 40), @(762, 50)) { for ($y = 660; $y -lt 690; $y += 2) { for ($x = $place[0]; $x -lt $place[0] + $place[1]; $x += 2) { if ([math]::Abs($p.GetPixel($x, $y).G - $q.GetPixel($x, $y).G) -gt 24) { $n++ } } } }
    $p.Dispose(); $q.Dispose(); $n
}
if ($h.Count -eq 4) {
    $same = (Different 1000 1020) + (Different 1010 1030); $other = Different 1000 1010
    Check "keyboard and controller show different buttons in the menu (difference $other, between two of a kind $same)" ($other -gt 60 -and $same -lt 12)
} else { Check 'the menu was photographed four times' $false }
Check 'pictures of the buttons were made' (@(Get-ChildItem "$dir\buttons*.png").Count -eq 3)
$log = Get-Content "$r\logs\game.log" -Raw
Check 'the free camera is on when the settings say so' $log.Contains('camera: free')
Check 'while a target is held, a swipe of the mouse is the next target to that side' ($log -match '(?s)next target to the right at 10[78]\d.*next target to the left at 11[45]\d')
# the two films at the start: one press of any of the four ends one, and a button that stays down does not end the next
$ini = "$r\config\game.ini"
[IO.File]::WriteAllText($ini, ([IO.File]::ReadAllText($ini) -replace 'videos = 0', 'videos = 1'), $u)
$ends = @(foreach ($way in @('60:pad,100:hold=150,330:esc', '60:key,100:bar,200:click,215:esc')) {
    $env:PK_TEST_USE = $way; $env:PK_PHOTOS = '90,400'; $env:PK_PHOTO_DIR = $dir -replace '\\', '/'
    Remove-Item "$dir\90.png", "$dir\400.png" -Confirm:$false -ErrorAction SilentlyContinue
    $p = Start-Process build\dev\pk_game_dev.exe -ArgumentList "`"$r`"" -PassThru
    $null = $p.Handle
    foreach ($k in 'PK_TEST_USE', 'PK_PHOTOS', 'PK_PHOTO_DIR') { Remove-Item "Env:$k" }
    $end = (Get-Date).AddSeconds(30)
    while (-not (Test-Path "$dir\400.png") -and (Get-Date) -lt $end -and -not $p.HasExited) { Start-Sleep -Milliseconds 200 }
    [void]$p.CloseMainWindow()
    if (-not $p.WaitForExit(8000)) { $p.Kill() }
    (@([regex]::Matches((Get-Content "$r\logs\game.log" -Raw), "video: '\\VIDEOS\\(\w+)\.PSS' track \d+, (\d+) pictures[^\n]*stopped by the player") | ForEach-Object { [int]$_.Groups[2].Value }) -join ' ')
})
$a = @($ends[0] -split ' '); $b = @($ends[1] -split ' ')
Check "the films at the start end with one press: controller, Esc; Space, left button (after $($ends -join '; ') pictures)" ($a.Count -eq 2 -and [int]$a[0] -lt 70 -and [int]$a[1] -gt 90 -and $b.Count -eq 2 -and [int]$b[0] -lt 70 -and [int]$b[1] -lt 70)
Remove-Item "$r\assets\extracted\disc\game.bin" -Confirm:$false -ErrorAction SilentlyContinue      # a link made by this test
"$script:checks checks, $script:bad failures; pictures in $dir"
exit $script:bad
