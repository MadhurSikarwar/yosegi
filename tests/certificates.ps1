# Whom the download of a model trusts, with certificates that are made here. Windows keeps old ones for years, and Python alone stumbles over them. That was the first fault that a person found, in the first files of 0.1.0.
# It changes whom this computer trusts, so it only runs in CI, on a computer that is thrown away.
# Usage: certificates.ps1 python-with-pip-and-numpy folder-with-separate.py
using namespace System.Security.Cryptography
using namespace System.Security.Cryptography.X509Certificates
param([Parameter(Mandatory, Position = 0)][string]$Python, [Parameter(Mandatory, Position = 1)][string]$Helper)
$ErrorActionPreference = 'Stop'; if (-not $env:CI) { throw 'This changes whom this computer trusts. It only runs in CI.' }
$script:bad = 0; $work = Join-Path $env:RUNNER_TEMP ('certificates-' + [guid]::NewGuid().ToString('N').Substring(0, 8)); New-Item -ItemType Directory $work | Out-Null
function Check([string]$what, [bool]$ok, $info = '') { if ($ok) { "ok   $what" } else { $script:bad++; "FAIL $what  [$info]" } }

function New-Certificate([string]$name, [RSA]$key, $issuer, [double]$from, [double]$to, [string]$server = '') {
    # In years from now. Whoever has no issuer signs for itself.
    $r = [CertificateRequest]::new("CN=$name", $key, [HashAlgorithmName]::SHA256, [RSASignaturePadding]::Pkcs1); $now = [DateTimeOffset]::UtcNow; $a = $now.AddDays(365 * $from); $b = $now.AddDays(365 * $to)
    $r.CertificateExtensions.Add([X509BasicConstraintsExtension]::new(-not $server, $false, 0, $true)); $r.CertificateExtensions.Add([X509SubjectKeyIdentifierExtension]::new($r.PublicKey, $false))
    $r.CertificateExtensions.Add([X509KeyUsageExtension]::new([X509KeyUsageFlags]$(if ($server) { 'DigitalSignature, KeyEncipherment' } else { 'KeyCertSign, CrlSign' }), $true))
    if ($server) { $n = [SubjectAlternativeNameBuilder]::new(); $n.AddDnsName($server); $r.CertificateExtensions.Add($n.Build()); $uses = [OidCollection]::new(); $null = $uses.Add([Oid]::new('1.3.6.1.5.5.7.3.1')); $r.CertificateExtensions.Add([X509EnhancedKeyUsageExtension]::new($uses, $false)) }
    if (-not $issuer) { return $r.CreateSelfSigned($a, $b) }
    $r.CertificateExtensions.Add([X509AuthorityKeyIdentifierExtension]::CreateFromCertificate($issuer, $true, $false)); $serial = [RandomNumberGenerator]::GetBytes(8); $serial[0] = 1; $r.Create($issuer, $a, $b, $serial)
}
function Set-Known($cert, [string]$store, [string]$whose, [bool]$there) { $s = [X509Store]::new($store, $whose); $s.Open('ReadWrite'); $c = [X509Certificate2]::new($cert.RawData); if ($there) { $s.Add($c) } else { $s.Remove($c) }; $s.Close() }
# What Python alone says, what Yosegi says, and how long that took.
function Ask($leaf, [RSA]$key) {
    "$($leaf.ExportCertificatePem())`n$($middle.ExportCertificatePem())" | Set-Content "$work\chain.pem" -Encoding ascii; $key.ExportPkcs8PrivateKeyPem() | Set-Content "$work\key.pem" -Encoding ascii
    $said = & $Python -I "$PSScriptRoot\helper\trust.py" $Helper "$work\chain.pem" "$work\key.pem" 2>&1 | ForEach-Object { "$_" }; $said | ForEach-Object { "     $_" } | Out-Host
    $r = @{ alone = ''; yosegi = ''; seconds = '99'; setup = '' }; foreach ($l in $said) { if ($l -match '^(alone|yosegi|seconds|setup): (.*)$') { $r[$Matches[1]] = $Matches[2] } }; $r
}

$rootKey = [RSA]::Create(2048); $middleKey = [RSA]::Create(2048); $key = [RSA]::Create(2048)
$root = New-Certificate 'Yosegi test root' $rootKey $null -10 10; $old = New-Certificate 'Yosegi test middle' $middleKey $root -6 -1; $middle = [RSACertificateExtensions]::CopyWithPrivateKey((New-Certificate 'Yosegi test middle' $middleKey $root -1 5), $middleKey)
$good = New-Certificate 'localhost' $key $middle -0.1 1 'localhost'; $ended = New-Certificate 'localhost' $key $middle -0.9 -0.1 'localhost'; $other = New-Certificate 'elsewhere.example' $key $middle -0.1 1 'elsewhere.example'
try {
    $r = Ask $good $key; Check 'a server that nobody vouches for is refused' ($r.yosegi -like 'This computer does not trust the connection to localhost (*' -and $r.alone -ne 'ok') $r.yosegi
    Check 'it says so at once, and does not blame the connection' ([double]$r.seconds -lt 5 -and $r.yosegi -notmatch 'Check the connection' -and $r.yosegi.Length -lt 240) "$($r.seconds) s, $($r.yosegi)"; Check 'and neither does the setup of FFmpeg' ($r.setup -like 'This computer does not trust the connection to localhost.*') $r.setup
    Set-Known $root 'Root' 'LocalMachine' $true; $r = Ask $good $key; Check 'one that Windows knows is trusted' ($r.yosegi -eq 'ok' -and $r.alone -eq 'ok' -and $r.setup -eq 'ok') "$($r.alone), $($r.yosegi), $($r.setup)"
    Set-Known $old 'CA' 'CurrentUser' $true; Check 'Windows keeps an old certificate' (Test-Path "Cert:\CurrentUser\CA\$($old.Thumbprint)"); $r = Ask $good $key
    Check 'with a certificate in Windows that has ended, Python alone gives up, as Yosegi did at first' ($r.alone -match 'expired') $r.alone; Check 'and Yosegi does not' ($r.yosegi -eq 'ok' -and $r.setup -eq 'ok') "$($r.yosegi), $($r.setup)"
    # The repair does not trust more than before.
    $r = Ask $ended $key; Check 'a server whose own certificate has ended is refused' ($r.yosegi -like 'This computer does not trust*' -and $r.setup -like 'This computer does not trust*') "$($r.yosegi), $($r.setup)"; $r = Ask $other $key; Check 'and one that has the certificate of another' ($r.yosegi -like 'This computer does not trust*') $r.yosegi
} finally { Set-Known $root 'Root' 'LocalMachine' $false; Set-Known $old 'CA' 'CurrentUser' $false; Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue }
if ($bad) { "$bad PROBLEMS"; exit 1 }; 'the right ones are trusted'; exit 0
