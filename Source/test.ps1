$ErrorActionPreference = 'Continue'
Set-Location $PSScriptRoot
$exe = Join-Path $env:TEMP 'port-check-tests.exe'
& "$HOME\wcu-tools\zig\zig.exe" cc tests.c app.rc -o $exe -O1 -municode -mcpu=baseline -target x86_64-windows.win10-gnu -lsetupapi -liphlpapi -lcfgmgr32 -lshlwapi -ladvapi32 -luser32 -lgdi32 -lshell32 -lole32 -ldwmapi -luuid -lbcrypt
if ($LASTEXITCODE -eq 0) { & $exe }
exit $LASTEXITCODE
