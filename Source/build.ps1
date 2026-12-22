param([switch]$Run)
$ErrorActionPreference = 'Stop'
$zig = "$HOME\wcu-tools\zig\zig.exe"
Set-Location $PSScriptRoot
$out = 'Port Check.exe'
# Windows 10/11 x64. app.ico comes from make-icon.ps1.
$a = @('cc','main.c','app.rc','-o',$out,'-Oz','-s','-municode','-mcpu=baseline','-target','x86_64-windows.win10-gnu',
  '-lsetupapi','-liphlpapi','-lcfgmgr32','-lshlwapi','-ladvapi32','-luser32','-lgdi32','-lshell32','-lole32','-ldwmapi','-luuid','-lbcrypt',
  '-Wl,/subsystem:windows')
$ErrorActionPreference = 'Continue'
& $zig @a 2>&1 | ForEach-Object { "$_" }
$ErrorActionPreference = 'Stop'
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
New-Item -ItemType Directory -Force ..\release\unsigned | Out-Null; Copy-Item $out ..\release\unsigned -Force                       # release\unsigned holds the copy to run
"built: $out  $([math]::Round((Get-Item $out).Length/1KB,1)) KB"
if ($Run) { Start-Process "..\release\unsigned\$out" }

