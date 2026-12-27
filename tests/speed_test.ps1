# The real window at 1920x1080 for about 40 seconds per setting: is the game's own speed kept, and does the limit of
# pictures per second do what it says? Close other games first; the window appears on the screen.
param([string[]]$Rates = @('auto', '60', '90'), [string]$Map = 'BOSS6', [string]$Exe = 'build\dev\pk_game_dev.exe')
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
if (Get-Process PKGame, pk_game_dev -ErrorAction SilentlyContinue) { 'the game is already open'; exit 1 }
Add-Type -Namespace Win -Name Api -MemberDefinition '[DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);'
$bad = 0
foreach ($rate in $Rates) {
    $r = "$root\temp\speed_$(Get-Date -Format yyyyMMddHHmmss)"
    foreach ($d in 'config', 'mods', 'saves', 'logs', 'assets\extracted\disc', 'assets\extracted\files') { New-Item -ItemType Directory -Force "$r\$d" | Out-Null }
    foreach ($f in 'assets\extracted\disc\game.bin', 'assets\extracted\files\SLUS_204.78') { New-Item -ItemType HardLink -Path "$r\$f" -Target "$root\$f" | Out-Null }
    [IO.File]::WriteAllText("$r\config\game.ini", "window_width = 1920`nwindow_height = 1080`nvideos = 0`nvolume_master = 0`nachievements = 0`nframe_rate = $rate`n")
    $env:PK_FIRST_MAP = $Map
    $p = Start-Process $Exe -ArgumentList $r -PassThru
    Remove-Item Env:PK_FIRST_MAP
    $null = $p.Handle
    foreach ($wait in 5, 3, 7) {
        Start-Sleep $wait; $p.Refresh()
        [void][Win.Api]::PostMessageW($p.MainWindowHandle, 0x100, [IntPtr]0x0D, [IntPtr]0x001c0001); Start-Sleep -Milliseconds 150
        [void][Win.Api]::PostMessageW($p.MainWindowHandle, 0x101, [IntPtr]0x0D, [IntPtr]([int64]0xc01c0001))
    }
    $c = $p.TotalProcessorTime.TotalSeconds; Start-Sleep 28; $p.Refresh(); $c = ($p.TotalProcessorTime.TotalSeconds - $c) / 28
    [void]$p.CloseMainWindow()
    if (-not $p.WaitForExit(8000)) { $p.Kill() }
    $log = Get-Content "$r\logs\game.log"
    $screen = [regex]::Match(($log -match 'picture: window')[0], 'screen ([\d.]+) Hz, ([\d.]+)')
    $wanted = [math]::Min([double]$screen.Groups[1].Value, [double]$screen.Groups[2].Value)       # V-Sync is on
    $lines = @($log -match '^pace:' | Select-Object -Last 2 | ForEach-Object { [regex]::Match($_, '(\d+) new pictures.*?(\d+) given') })
    foreach ($l in $lines) {
        $new = [int]$l.Groups[1].Value; $given = [int]$l.Groups[2].Value
        # a limit is kept, and at least 97 of 100 wanted pictures arrive
        $ok = $new -ge 590 -and $given -ge 9.7 * [math]::Min($wanted, 1000) -and $given -le 10.4 * $wanted
        if (-not $ok) { $bad++ }
        "$(if ($ok) { 'ok   ' } else { 'FAIL ' }) $rate (wanted $wanted): game $($new / 10) of 59.9 per second, $($given / 10) shown, $([math]::Round($c, 1)) processor cores"
    }
    if ($lines.Count -lt 2) { $bad++; "FAIL  ${rate}: no measurement" }
    Remove-Item "$r\assets\extracted\disc\game.bin" -Confirm:$false
}
"$bad failures"
exit $bad
