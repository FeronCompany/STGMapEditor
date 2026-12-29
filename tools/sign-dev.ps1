param(
    [switch]$Setup,
    [string]$Path = "",
    [string]$Only = ""
)

$ErrorActionPreference = "Stop"
$subject = "CN=PDCreator Dev Code Signing"

function Get-DevSigningCert {
    $certs = Get-ChildItem -Path "Cert:\CurrentUser\My" -CodeSigningCert -ErrorAction SilentlyContinue |
        Where-Object {
            $_.Subject -eq $subject -and $_.HasPrivateKey -and $_.NotAfter -gt (Get-Date)
        } | Sort-Object NotAfter -Descending
    if ($certs) { return $certs[0] }
    return $null
}

if ($Setup) {
    $cert = Get-DevSigningCert
    if (-not $cert) {
        $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $subject `
            -FriendlyName "PDCreator Dev Code Signing" `
            -CertStoreLocation "Cert:\CurrentUser\My" `
            -KeyLength 2048 -HashAlgorithm SHA256 -KeyExportPolicy NonExportable `
            -NotAfter (Get-Date).AddYears(5)
        Write-Host "Created dev signing certificate: $($cert.Thumbprint)"
    } else {
        Write-Host "Reusing dev signing certificate: $($cert.Thumbprint)"
    }
    $cerPath = Join-Path $env:TEMP ("pdc_dev_sign_" + $cert.Thumbprint + ".cer")
    Export-Certificate -Cert $cert -FilePath $cerPath -Type CERT -Force | Out-Null
    foreach ($store in @("Cert:\CurrentUser\Root", "Cert:\CurrentUser\TrustedPublisher")) {
        $existing = Get-ChildItem $store -ErrorAction SilentlyContinue |
            Where-Object { $_.Thumbprint -eq $cert.Thumbprint }
        if (-not $existing) {
            Import-Certificate -FilePath $cerPath -CertStoreLocation $store | Out-Null
        }
    }
    Remove-Item $cerPath -Force -ErrorAction SilentlyContinue
    Write-Host "Trusted the dev signing certificate for the current user."
    Write-Host "Run build.bat (or this script without -Setup) to sign STGMapEditor.exe / StgRuntime.exe."
    exit 0
}

$cert = Get-DevSigningCert
if (-not $cert) {
    Write-Host "No local dev signing certificate; skipping signing. Run tools\sign-dev.ps1 -Setup once to enable."
    exit 0
}
if (-not $Path) {
    $Path = Join-Path (Split-Path -Parent $PSScriptRoot) "build"
}
if ($Only) {
    $targets = @($Only)
} else {
    $targets = @("STGMapEditor.exe", "StgRuntime.exe")
}
foreach ($name in $targets) {
    $file = Join-Path $Path $name
    if (-not (Test-Path -LiteralPath $file)) { continue }
    try {
        $current = Get-AuthenticodeSignature -LiteralPath $file
        if ($current.Status -eq "Valid" -and $current.SignerCertificate -and
            $current.SignerCertificate.Thumbprint -eq $cert.Thumbprint) {
            continue
        }
        $result = Set-AuthenticodeSignature -LiteralPath $file -Certificate $cert -HashAlgorithm SHA256
        if ($result.Status -ne "Valid") {
            Write-Warning "Signing $name failed: $($result.Status) $($result.StatusMessage)"
        } else {
            Write-Host "Signed $name with dev certificate $($cert.Thumbprint)"
        }
    } catch {
        Write-Warning "Signing $name failed: $($_.Exception.Message)"
    }
}
exit 0
