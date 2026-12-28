# Every test, about seven minutes. Independent parts run at the same time.
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
New-Item -ItemType Directory -Force "$root\temp" | Out-Null
$stamp = Get-Date -Format yyyyMMddHHmmss
$jobs = [ordered]@{}
function Add-Job1($name, $exe, $arguments) {
    $jobs[$name] = Start-Process $exe -ArgumentList $arguments -WindowStyle Hidden -PassThru -WorkingDirectory $root -RedirectStandardOutput "$root\temp\test_${stamp}_$name.txt"
    $null = $jobs[$name].Handle                 # keeps the exit code available
}
$disc = 'assets\extracted\disc\game.bin'
Add-Job1 'mouse' 'build\dev\mouse_test.exe' @('-')
Add-Job1 'arithmetic' 'build\dev\guest_math_test.exe' @('-')
New-Item -ItemType Directory -Force "$root\temp\drawing_$stamp" | Out-Null
Add-Job1 'drawing' 'build\dev\drawing_test.exe' @("temp\drawing_$stamp")
Add-Job1 'drawing_tv' 'build\dev\drawing_test.exe' @("temp\drawing_$stamp", 'mixed')
Add-Job1 'drawing_fast' 'build\dev\drawing_test.exe' @("temp\drawing_$stamp", 'burst')
Add-Job1 'card_and_pad' 'build\dev\service_test.exe' @('assets\extracted\files\SLUS_204.78', "temp\card_$stamp")
foreach ($v in @(@('LOGOS', 685), @('PKLOGO', 271), @('DEMO', 901), @('INTRO', 7969), @('OUTRO', 1204))) { Add-Job1 "video_$($v[0])" 'build\dev\video_test.exe' @($disc, "\VIDEOS\$($v[0]).PSS", $v[1]) }
Add-Job1 'playthrough' 'powershell' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\playthrough_test.ps1')
$jobs.Keys | Where-Object { $_ -ne 'playthrough' } | ForEach-Object { $jobs[$_] } | Wait-Process -Timeout 120
Add-Job1 'pc_side' 'powershell' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\pc_side_test.ps1')
Add-Job1 'start_up' 'powershell' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\boot_test.ps1')
$jobs['start_up'] | Wait-Process -Timeout 90
Add-Job1 'levels' 'powershell' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\levels_test.ps1')
$jobs['levels'] | Wait-Process -Timeout 200
Add-Job1 'picture' 'powershell' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\picture_test.ps1')
$jobs['picture'] | Wait-Process -Timeout 200
$jobs['pc_side'] | Wait-Process -Timeout 400
Add-Job1 'achievements' 'powershell' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\ra_test.ps1')
Add-Job1 'mods' 'powershell' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\mods_test.ps1')
$jobs['mods'] | Wait-Process -Timeout 120
Add-Job1 'repeat' 'powershell' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\repeat_test.ps1')
$jobs['repeat'] | Wait-Process -Timeout 90
$jobs['achievements'] | Wait-Process -Timeout 150
Add-Job1 'window' 'powershell' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\window_test.ps1')
$jobs['window'] | Wait-Process -Timeout 90
Add-Job1 'camera' 'powershell' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\camera_test.ps1')
$jobs['camera'] | Wait-Process -Timeout 120
Add-Job1 'scenes' 'powershell' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\scene_test.ps1')
$jobs['scenes'] | Wait-Process -Timeout 120
$jobs['playthrough'] | Wait-Process -Timeout 600
$failed = 0
foreach ($n in $jobs.Keys) {
    $ok = $jobs[$n].ExitCode -eq 0
    if (-not $ok) { $failed++ }
    "$(if ($ok) { 'ok   ' } else { 'FAIL ' }) $n - $(Get-Content "$root\temp\test_${stamp}_$n.txt" -Tail 1)"
}
"$($jobs.Count) groups, $failed failures"
if ($failed -eq 0) { "$(Get-Date -Format s)  $($jobs.Count) groups, 0 failures" | Set-Content "$root\logs\tests_passed.txt" }
exit $failed
