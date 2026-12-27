# Settings, mods, saves and launcher. First the original game itself makes a save: three levels finished (the hero is
# carried to the exits, as in the play-through test) and all sixty items marked as found. Then core_test and the
# launcher's pages work with that save.
param([switch]$NoGame)
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
$base = "temp\pcside_$(Get-Date -Format yyyyMMddHHmmss)"
New-Item -ItemType Directory -Force $base | Out-Null
$tour = @(Get-Content tests\playthrough.txt | Where-Object { $_ -match '^(START|MAP1|WLD1LV[123]) ' }) + 'WLD1LV1 1000 poke d02a40 ffffffff', 'WLD1LV1 1000 poke d02a44 ffffffff'
$tour | Set-Content "$base\tour.txt" -Encoding ascii
$env:PK_TOUR = "$root\$base\tour.txt"; $env:PK_SPEED = '0'
$p = Start-Process build\dev\boot_probe.exe -WindowStyle Hidden -PassThru -RedirectStandardOutput "$base\game.log" -ArgumentList 'assets\extracted\files\SLUS_204.78', 'assets\extracted\disc\game.bin', "$base\card", 600
$env:PK_TOUR = $env:PK_SPEED = $null
# finished when the fourth level has been loaded and the save has been written before it
$end = (Get-Date).AddSeconds(150)
while (-not $p.HasExited -and (Get-Date) -lt $end) {
    Start-Sleep -Milliseconds 500
    $f = [IO.File]::Open("$root\$base\game.log", 'Open', 'Read', 'ReadWrite'); $t = (New-Object IO.StreamReader $f).ReadToEnd(); $f.Close()
    if ($t -match 'tour: map \d+ WLD1LV4') { Start-Sleep 1; break }
}
if (-not $p.HasExited) { $p.Kill(); $p.WaitForExit() }
$save = Get-ChildItem "$base\card" -Recurse -Directory -Filter 'BASLUS-20478pksave' -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $save) { 'FAIL  the game made no save'; exit 1 }
$c = Start-Process build\dev\core_test.exe -WindowStyle Hidden -PassThru -RedirectStandardOutput "$base\core.log" -ArgumentList "$base\core", $save.Parent.FullName, $root
$null = $c.Handle
$launcher = @{ Sample = $save.FullName }
if ($NoGame) { $launcher.NoGame = $true }
$out = & "$PSScriptRoot\launcher_test.ps1" @launcher
$code = $LASTEXITCODE
$c | Wait-Process -Timeout 100
Get-Content "$base\core.log" | Where-Object { $_ -notlike 'ok*' }
$out
$core = Get-Content "$base\core.log" -Tail 1
"saves and mods: $core; launcher: $(@($out)[-1])"
exit [int]($code -ne 0 -or $c.ExitCode -ne 0)
