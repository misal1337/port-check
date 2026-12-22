# Signs the exe in release\unsigned into release\signed\<version>. SimplySign Desktop has to be logged in.
$ErrorActionPreference = 'Stop'
$thumb = '37D93907D31141625DE81027CDAAC9AECBCBDF33'
$ver = [regex]::Match((Get-Content "$PSScriptRoot\version.h" -Raw), 'VER_STR\s+"([^"]+)"').Groups[1].Value
$cert = Get-Item "Cert:\CurrentUser\My\$thumb"
$dir = "$PSScriptRoot\..\release\signed\$ver"
New-Item -ItemType Directory -Force $dir | Out-Null
$exe = Join-Path (Resolve-Path $dir) 'Port.Check.exe'
Copy-Item "$PSScriptRoot\..\release\unsigned\Port Check.exe" $exe -Force
if ((Get-Item $exe).VersionInfo.ProductVersion -ne $ver) { throw 'The exe is another version.' }
for ($i = 1; $i -le 3; $i++) {                         # the timestamp server sometimes needs a second try
    $r = Set-AuthenticodeSignature -FilePath $exe -Certificate $cert -HashAlgorithm SHA256 -TimestampServer 'http://time.certum.pl' -IncludeChain All
    if ($r.Status -eq 'Valid') { break }
    "attempt $i : $($r.StatusMessage)"; Start-Sleep 5
}
$s = Get-AuthenticodeSignature $exe
if ($s.Status -ne 'Valid' -or $s.SignerCertificate.Thumbprint -ne $thumb -or -not $s.TimeStamperCertificate) { throw "Not signed: $($s.StatusMessage)" }
"signed and timestamped: $exe"
"SHA-256 $((Get-FileHash $exe).Hash.ToLower())"
