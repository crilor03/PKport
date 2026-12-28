# A list with the site's 35 numbers and invented names, for judging without account, page or connection. Usage: site_list.ps1 <folder>
param([string]$To)
$items = foreach ($i in 504188..504202 + 506108..506114 + 519481..519490 + 522123, 540219, 540220) { "{`"id`": $i, `"points`": 5, `"title`": `"T$i`", `"description`": `"Invented`", `"badge`": `"`", `"badge_locked`": `"`", `"progress`": `"`", `"percent`": 0, `"unlocked`": false, `"when`": 0, `"conditions`": `"`"}" }
New-Item -ItemType Directory -Force "$To\cache\achievements", "$To\config" | Out-Null
[IO.File]::WriteAllText("$To\cache\achievements\list.json", "{`"user`": `"`", `"game`": `"Test`", `"notice`": `"`", `"time`": `"`", `"achievements`": [$($items -join ',')]}", (New-Object Text.UTF8Encoding $false))
