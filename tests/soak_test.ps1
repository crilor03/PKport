# A random player in every level of the story, forty seconds each, as fast as the computer can.
# It proves that nothing breaks under any input; it does not prove that a level can be won.
param([int]$Seconds = 40, [int]$Seed = (Get-Random -Maximum 100000))
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
$dir = "temp\soak_$(Get-Date -Format yyyyMMddHHmmss)"
New-Item -ItemType Directory -Force $dir | Out-Null
$maps = 'WLD1LV1', 'WLD1LV2', 'WLD1LV3', 'WLD1LV4', 'WLD2LV1', 'WLD2LV2', 'WLD2LV3', 'BOSS6', 'WLD3LV1', 'WLD3LV2', 'WLD3LV3', 'WLD4LV1', 'ZONMAP'
$env:PK_SPEED = '0'
$jobs = @(); $n = 0
foreach ($m in $maps) {
    while (@($jobs | Where-Object { -not $_.p.HasExited }).Count -ge 6) { Start-Sleep -Milliseconds 100 }
    $p = Start-Process build\dev\boot_probe.exe -WindowStyle Hidden -PassThru -RedirectStandardOutput "$dir\$m.log" -ArgumentList 'assets\extracted\files\SLUS_204.78', 'assets\extracted\disc\game.bin', "$dir\card_$m", $Seconds, "bot:$($Seed + $n)", $m
    $null = $p.Handle
    $jobs += @{ m = $m; p = $p }
    $n++
}
Remove-Item Env:PK_SPEED
$jobs | ForEach-Object { $_.p } | Wait-Process -Timeout 300 -ErrorAction SilentlyContinue
$bad = 0
foreach ($j in $jobs) {
    if (-not $j.p.HasExited) { $j.p.Kill() }
    $t = [IO.File]::ReadAllText("$root\$dir\$($j.m).log")
    $stop = [regex]::Match($t, 'STOP: ([^\r\n]*)').Groups[1].Value
    $ok = $stop -match 'time' -and $t.Contains("GAMEBIN\$($j.m)\") -or $stop -match 'time' -and $t.ToUpper().Contains("$($j.m)\$($j.m)")
    if (-not $ok) { $bad++ }
    "$(if ($ok) { 'ok   ' } else { 'FAIL ' }) $($j.m): $stop, exit $($j.p.ExitCode)"
}
"$($maps.Count) levels, $Seconds seconds each, seed $Seed, $bad failures"
exit $bad
