# Signs programs, with what the environment names. Without any of it nothing is signed, and that is said.
# Usage: powershell -ExecutionPolicy Bypass -File scripts\sign.ps1 file...
#   YOSEGI_SIGN_THUMBPRINT names a certificate in the store of the current user, with its key on a token, in a service or in the store itself.
#   YOSEGI_SIGN_DLIB and YOSEGI_SIGN_METADATA stand for a service that signtool asks through a library, such as Azure Artifact Signing: the library, and the file that names the account.
# This script never sees a password. docs/RELEASE.md says how to get a certificate.
param([Parameter(Mandatory, Position = 0)][string[]]$File)
$ErrorActionPreference = 'Stop'; $global:LASTEXITCODE = 0
$id = $env:YOSEGI_SIGN_THUMBPRINT; $library = $env:YOSEGI_SIGN_DLIB; $account = $env:YOSEGI_SIGN_METADATA
if (-not $id -and -not $library) { Write-Warning "$(($File | Split-Path -Leaf) -join ' and ') not signed: neither YOSEGI_SIGN_THUMBPRINT nor YOSEGI_SIGN_DLIB is set"; return }
if ($id -and $library) { throw 'YOSEGI_SIGN_THUMBPRINT and YOSEGI_SIGN_DLIB are both set. Only one of them can sign.' }
if ($id -and $id -notmatch '^[0-9A-Fa-f]{40}$') { throw 'YOSEGI_SIGN_THUMBPRINT is not a thumbprint' }
if ($library) { foreach ($f in $library, $account) { if (-not $f -or -not (Test-Path $f -PathType Leaf)) { throw "YOSEGI_SIGN_DLIB and YOSEGI_SIGN_METADATA have to name files that are there. '$f' is not." } } }
$tool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\signtool.exe" -ErrorAction SilentlyContinue | Sort-Object { [version]$_.Directory.Parent.Name } | Select-Object -Last 1
if (-not $tool) { throw 'signtool is missing. It comes with the Windows SDK.' }
# The time is signed too, so that the signature stays good after the certificate has ended. Those of a service last only a few days.
$clock = if ($env:YOSEGI_SIGN_CLOCK) { $env:YOSEGI_SIGN_CLOCK } elseif ($library) { 'http://timestamp.acs.microsoft.com' } else { 'http://timestamp.digicert.com' }
if ($library -and $clock -eq 'none') { throw 'A certificate that lasts a few days needs a signed time' }
$who = if ($library) { '/dlib', $library, '/dmdf', $account } else { '/sha1', $id }
& $tool.FullName sign $who /fd SHA256 $(if ($clock -ne 'none') { '/tr', $clock, '/td', 'SHA256' }) /d Yosegi $File; if ($LASTEXITCODE) { return }
if ($clock -ne 'none') { & $tool.FullName verify /pa /all $File }
