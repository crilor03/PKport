# RetroAchievements against a pretend server on this computer: the rules (ra_test), the launcher's page, and the real
# game with its notifications. The invented achievements are marked as such and nothing reaches the real site.
param([switch]$NoGame, [switch]$RulesOnly)
$root = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $root
$dir = "temp\ra_$(Get-Date -Format yyyyMMddHHmmss)"
$u = New-Object Text.UTF8Encoding $false
$script:checks = 0; $script:bad = 0
function Check($name, $ok) { $script:checks++; if ($ok) { "ok    $name" } else { "FAIL  $name"; $script:bad++ } }
function New-Root($name) {
    $r = "$root\$dir\$name"
    foreach ($d in 'config', 'mods', 'saves', 'logs', 'assets\extracted\disc', 'assets\extracted\files', 'assets\processed\launcher') { New-Item -ItemType Directory -Force "$r\$d" | Out-Null }
    foreach ($f in 'assets\extracted\disc\game.bin', 'assets\extracted\files\SLUS_204.78') { New-Item -ItemType HardLink -Path "$r\$f" -Target "$root\$f" | Out-Null }
    if (Test-Path assets\processed\launcher) { Copy-Item assets\processed\launcher\*.png "$r\assets\processed\launcher" }
    [IO.File]::WriteAllText("$r\config\game.ini", "language = en`nvolume_master = 0`nwindow_width = 1280`nwindow_height = 720`nvideos = 0`n", $u)
    $r
}
function Start-Server($name, $kind) {
    $p = Start-Process python -ArgumentList (@('-I', 'tests\ra_server.py', "$dir\$name.port") + $kind) -WindowStyle Hidden -PassThru
    $end = (Get-Date).AddSeconds(10)
    while (-not (Test-Path "$dir\$name.port") -or -not (Get-Content "$dir\$name.port")) { if ((Get-Date) -gt $end) { throw 'the test server did not start' }; Start-Sleep -Milliseconds 50 }
    @{ process = $p; at = "http://127.0.0.1:$(Get-Content "$dir\$name.port")" }
}
New-Item -ItemType Directory -Force $dir | Out-Null
$servers = @(); $roots = @()
try {
    $a = Start-Server 'rules' @(); $servers += $a
    $ra = New-Root 'rules'; $roots += $ra
    $env:PK_RA_HOST = $a.at
    $rules = Start-Process build\dev\ra_test.exe -ArgumentList 'rules', $ra -WindowStyle Hidden -PassThru -RedirectStandardOutput "$dir\rules.log"
    $null = $rules.Handle
    $other = [bool](Get-Process PKGame, pk_game_dev -ErrorAction SilentlyContinue)
    if (-not $RulesOnly) {
        # login in the launcher, PLAY, unlocks in the real game, and back in the list
        $b = Start-Server 'game' @('game'); $servers += $b
        $rb = New-Root 'play'; $roots += $rb
        $env:PK_RA_HOST = $b.at; $env:PK_FIRST_MAP = 'WLD1LV1'; $env:PK_PHOTOGRAPHS = "$root\$dir\popup" -replace '\\', '/'
        $lines = @('click nav:achievements', 'see Out of the Observatory', 'see 0 of 33', "shot $dir/own.png", 'click ra:connect', 'see LOG IN', 'blocked ra:login', "shot $dir/login.png",
            'click ra:user', 'type tester', 'click ra:password', 'type wrong', 'hide wrong', 'click ra:login', 'wait Invalid user/password', "shot $dir/login_wrong.png",
            'click ra:password', 'type test-pass', 'key Return', 'wait Tester', 'wait First steps', 'see 1 of 5', 'pause 1500', "shot $dir/list.png")
        if (-not $NoGame -and -not $other) {
            $lines += @('click play', 'wait The game is running', 'wait Connected', 'pause 4000', 'start', 'pause 2000', 'start', 'pause 6000', 'start', 'pause 24000', "shot $dir/while_playing.png", 'close', 'wait Welcome back.', 'wait 4 of 5', "shot $dir/list_after.png")
        }
        $lines += @('click ra:filter>', 'see Locked', "shot $dir/locked.png", 'click ra:refresh', 'pause 800', 'click ra:logout', 'see Log out?', 'click dialog1', 'click ra:logout', 'click dialog0', 'wait CONNECT', 'click ra:filter>', 'click ra:filter>', 'wait First steps', "shot $dir/logged_out.png", 'click ra:connect', 'see LOG IN', 'click ra:back', 'see First steps')
        [IO.File]::WriteAllText("$root\$dir\launcher.txt", ($lines -join "`n"), $u)
        $launcher = Start-Process build\dev\pk_launcher_dev.exe -ArgumentList '--root', $rb, '--test', "$dir\launcher.txt" -WindowStyle Hidden -PassThru -RedirectStandardOutput "$dir\launcher.log"
        $null = $launcher.Handle
        $launcher | Wait-Process -Timeout 110 -ErrorAction SilentlyContinue
        if (-not $launcher.HasExited) { $launcher.Kill() }
    }
    if (-not $RulesOnly) {
        # nobody is logged in and no server answers: the site's conditions, heard once, are judged on this computer
        $rc = New-Root 'local'; $roots += $rc
        New-Item -ItemType Directory -Force "$rc\cache\achievements" | Out-Null
        Copy-Item "$rb\cache\achievements\list.json" "$rc\cache\achievements\list.json" -ErrorAction SilentlyContinue
        Remove-Item Env:PK_RA_HOST, Env:PK_FIRST_MAP, Env:PK_PHOTOGRAPHS -ErrorAction SilentlyContinue
        $env:PK_JUDGE = $rc -replace '\\', '/'; $env:PK_SPEED = '0'
        $local = Start-Process build\dev\boot_probe.exe -ArgumentList 'assets\extracted\files\SLUS_204.78', 'assets\extracted\disc\game.bin', "$dir\card", '16', 'start@60', 'WLD1LV1' -WindowStyle Hidden -PassThru -RedirectStandardOutput "$dir\local.log"
        Remove-Item Env:PK_JUDGE, Env:PK_SPEED
        $local | Wait-Process -Timeout 60 -ErrorAction SilentlyContinue
        if (-not $local.HasExited) { $local.Kill() }
        $said = Get-Content "$dir\local.log" -Raw -Encoding utf8
        Check 'without account and connection the site''s conditions unlock on this computer, in order' ($said -match "(?s)unlocked 9002 [^\n]*on this computer.*unlocked 9003 .*unlocked 9004 " -and $said -notmatch 'unlocked 900[15] ')
        $kept = Get-Content "$rc\config\achievements.json" -Raw -ErrorAction SilentlyContinue | ConvertFrom-Json
        Check 'and are kept there' (@($kept.site | Where-Object { $_.when -gt 0 }).Count -eq 3)
    }
    if (-not $RulesOnly) {
        # the site's page, saved by the player: an invented one, with its grey pictures; the coloured ones come from the server
        $rd = New-Root 'page'; $roots += $rd
        $saved = "$rd\reference\achievements\Invented game_files"
        New-Item -ItemType Directory -Force $saved | Out-Null
        $grey = Get-ChildItem "$rb\cache\achievements\badges\*.png" | Select-Object -First 1
        $two = foreach ($n in 1, 2) { Copy-Item $grey.FullName "$saved\7770${n}_lock.png"; "{`"badgeLockedUrl`":`"$($b.at -replace '/', '\/')\/Badge\/7770${n}_lock.png`",`"badgeUnlockedUrl`":`"$($b.at -replace '/', '\/')\/Badge\/7770$n.png`",`"id`":50418$(7 + $n),`"title`":`"Invented $n`",`"description`":`"Clear something`",`"points`":5}" }
        [IO.File]::WriteAllText("$rd\reference\achievements\Invented game.html", "<html><body><script data-page=`"app`" type=`"application/json`">{`"component`":`"x`",`"props`":{`"game`":{`"title`":`"Invented game`",`"gameAchievementSets`":[{`"achievementSet`":{`"achievements`":[$($two -join ',')]}}]}}}</script></body></html>", $u)
        [IO.File]::WriteAllText("$rd\config\achievements.json", '{"own":[],"site":[{"id":504188,"when":1766800000,"progress":"","percent":0}]}', $u)
        [IO.File]::WriteAllText("$root\$dir\page.txt", ("click nav:achievements`nwait Invented 1`nsee Invented 2`nsee 1 of 2`npause 2500`nshot $dir/page.png"), $u)
        $env:PK_RA_HOST = $b.at
        $page = Start-Process build\dev\pk_launcher_dev.exe -ArgumentList '--root', $rd, '--test', "$dir\page.txt" -WindowStyle Hidden -PassThru -RedirectStandardOutput "$dir\page.log"
        $null = $page.Handle
        Remove-Item Env:PK_RA_HOST
        $page | Wait-Process -Timeout 40 -ErrorAction SilentlyContinue
        if (-not $page.HasExited) { $page.Kill() }
        $badges = @(Get-ChildItem "$rd\cache\achievements\badges" -Filter '7770*.png' -ErrorAction SilentlyContinue | ForEach-Object Name) -join ' '
        Check "the saved page becomes the list, with grey and coloured pictures ($badges)" ((Get-Content "$dir\page.log" -Tail 1) -eq '0 failures' -and $badges -eq '77701.png 77701_lock.png 77702.png 77702_lock.png')
    }
    $rules | Wait-Process -Timeout 100 -ErrorAction SilentlyContinue
    if (-not $rules.HasExited) { $rules.Kill() }
    $log = @(Get-Content "$dir\rules.log" -Encoding utf8)
    $log | Where-Object { $_ -like 'FAIL*' }
    Check "rules: $($log[-1])" ($log[-1] -like '*, 0 failures')
    if (-not $RulesOnly) {
        $log = @(Get-Content "$dir\launcher.log" -Encoding utf8)
        $log | Where-Object { $_ -like 'FAIL*' } | Select-Object -First 6
        Check "the launcher's page ($(@($log | Where-Object { $_ -like 'ok *' }).Count) steps)" ($log[-1] -eq '0 failures')
        if (-not $NoGame -and -not $other) {
            $game = Get-Content "$rb\logs\game.log" -Raw -Encoding utf8
            Check 'the running game unlocks three achievements from its own memory, in order' ($game -match "(?s)unlocked 9002 .*unlocked 9003 .*unlocked 9004 " -and $game -notmatch 'unlocked 900[15] ')
            Check 'each has its notification, one after the other' ($game -match "(?s)notification: Test Game.*notification: First steps.*notification: Still standing.*notification: A long title")
            $sent = (Invoke-WebRequest "$($b.at)/control?log" -UseBasicParsing).Content
            if ($sent -is [byte[]]) { $sent = [Text.Encoding]::UTF8.GetString($sent) }
            Check 'the server had three casual unlocks and nothing else' (([regex]::Matches($sent, 'r=awardachievement[^\n]*&h=0&')).Count -eq 3 -and $sent -notmatch 'r=awardachievement[^\n]*&h=1&' -and $sent -notmatch 'submitlb')
            $secret = @(Get-ChildItem $rb -Recurse -File -Include *.log, *.json, *.ini, *.token | Where-Object { $t = [IO.File]::ReadAllText($_.FullName); $t.Contains('token-1') -or $t.Contains('test-pass') })
            Check 'no password or token in any file' ($secret.Count -eq 0)
        } elseif ($other) { 'note  the game was not tried: it is already open' }
    }
} finally {
    foreach ($s in $servers) { if (-not $s.process.HasExited) { $s.process.Kill() } }
    foreach ($r in $roots) { Remove-Item "$r\assets\extracted\disc\game.bin" -Confirm:$false -ErrorAction SilentlyContinue }     # links made by this test
    foreach ($v in 'PK_RA_HOST', 'PK_FIRST_MAP', 'PK_PHOTOGRAPHS') { Remove-Item "Env:$v" -ErrorAction SilentlyContinue }
}
"$script:checks checks, $script:bad failures; pictures in $dir"
exit [int]($script:bad -gt 0)
