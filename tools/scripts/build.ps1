# Development build. Uses only tools and temporary folders inside the workspace.
param([switch]$Translate, [string]$Target = 'all', [int]$Jobs = 9)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$env:TEMP = "$root\temp"; $env:TMP = "$root\temp"; $env:PYTHONDONTWRITEBYTECODE = '1'
$bin = "$root\tools\llvm-mingw\llvm-mingw-20261215-ucrt-x86_64\bin"
$cmake = "$root\tools\cmake\cmake-4.5.2-windows-x86_64\bin\cmake.exe"
$env:PATH = "$bin;$root\tools\ninja;$env:PATH"
$cxx = "$bin\x86_64-w64-mingw32-clang++.exe" -replace '\\', '/'
$files = "$root\assets\extracted"
if ($Translate) {
    python -I "$root\tools\scripts\code_survey.py" "$files\files\SLUS_204.78" "$files\analysis\survey.json" | Out-File "$root\logs\survey.log"
    if ($LASTEXITCODE) { exit 1 }
    python -I "$root\tools\scripts\recompile.py" "$files\files\SLUS_204.78" "$files\analysis\survey.json" "$root\build\generated" 72
    if ($LASTEXITCODE) { exit 1 }
    python -I "$root\tools\scripts\recompile_vu.py" "$root\build\generated\vu_programs.cpp" "$files\programs" "$files\files\SLUS_204.78"
    if ($LASTEXITCODE) { exit 1 }
}
# The programs wear the PK medallion of the player's own disc, once the launcher has made its pictures.
$medal = "$root\assets\processed\launcher\medal.png"; $icon = "$root\build\pk.ico"
if ((Test-Path $medal) -and (-not (Test-Path $icon) -or (Get-Item $icon).LastWriteTime -lt (Get-Item $medal).LastWriteTime)) { & "$root\tools\scripts\make_icon.ps1" -From $medal -To $icon }
& $cmake -S $root -B "$root\build\dev" -G Ninja "-DCMAKE_CXX_COMPILER=$cxx" "-DCMAKE_C_COMPILER=$($cxx -replace 'clang\+\+', 'clang')" | Out-File "$root\logs\configure.log"
if ($LASTEXITCODE) { Get-Content "$root\logs\configure.log" -Tail 30; exit 1 }
$t = Get-Date
& $cmake --build "$root\build\dev" --target $Target -j $Jobs | Out-File "$root\logs\build.log"
$code = $LASTEXITCODE
if ($code) { Select-String -Path "$root\logs\build.log" -Pattern 'error' | Select-Object -First 30 -ExpandProperty Line }
"build exit $code in $([int]((Get-Date) - $t).TotalSeconds)s"
exit $code
