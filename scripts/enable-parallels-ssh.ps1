[CmdletBinding()]
param(
    # Paste the CONTENTS of a dedicated .pub file. The private key stays on the Mac.
    [Parameter(Mandatory = $true)]
    [string] $PublicKey,

    # Default Parallels Shared Network address for the Mac host. Override when
    # using a custom Parallels network, bridged networking, or another client.
    [string] $TrustedClientAddress = '10.211.55.2'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Assert-Administrator {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = [Security.Principal.WindowsPrincipal]::new($identity)
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw 'Run this script from an elevated PowerShell window (Run as administrator).'
    }
}

function Set-RestrictedAcl([string] $Path, [string[]] $Accounts) {
    & icacls.exe $Path /inheritance:r /grant:r @Accounts | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "Could not set a restricted ACL on $Path (icacls exit $LASTEXITCODE)."
    }
}

Assert-Administrator

if ($PublicKey -notmatch '^ssh-ed25519\s+[A-Za-z0-9+/]+={0,2}(\s+.*)?$') {
    throw 'PublicKey must be one ssh-ed25519 public key line. Do not provide a private key.'
}

$parsedAddress = $null
if (-not [Net.IPAddress]::TryParse($TrustedClientAddress, [ref] $parsedAddress) -or
    $parsedAddress.AddressFamily -ne [Net.Sockets.AddressFamily]::InterNetwork) {
    throw 'TrustedClientAddress must be one IPv4 address (not a subnet).'
}

$sshUser = [Environment]::UserName
if ($sshUser -notmatch '^[A-Za-z0-9._-]+$') {
    throw "The current Windows username '$sshUser' cannot be safely placed in sshd_config. Use a local account with a simple username."
}

$capability = Get-WindowsCapability -Online -Name 'OpenSSH.Server~~~~0.0.1.0'
if ($capability.State -ne 'Installed') {
    Write-Host 'Installing Windows OpenSSH Server capability...'
    Add-WindowsCapability -Online -Name 'OpenSSH.Server~~~~0.0.1.0' | Out-Null
}

$sshd = Join-Path $env:WINDIR 'System32\OpenSSH\sshd.exe'
if (-not (Test-Path $sshd)) {
    throw "OpenSSH Server installation did not provide sshd.exe at $sshd."
}

$sshRoot = Join-Path $env:ProgramData 'ssh'
$configPath = Join-Path $sshRoot 'sshd_config'
if (-not (Test-Path $configPath)) {
    throw "OpenSSH configuration was not created at $configPath."
}

$windowsIdentity = [Security.Principal.WindowsIdentity]::GetCurrent()
$isAdminAccount = ([Security.Principal.WindowsPrincipal]::new($windowsIdentity)).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if ($isAdminAccount) {
    # Windows OpenSSH requires this special file for members of Administrators.
    $authorizedKeys = Join-Path $sshRoot 'administrators_authorized_keys'
    $aclAccounts = @('*S-1-5-32-544:(F)', 'SYSTEM:(F)')
} else {
    $sshUserDir = Join-Path $env:USERPROFILE '.ssh'
    New-Item -ItemType Directory -Force -Path $sshUserDir | Out-Null
    $authorizedKeys = Join-Path $sshUserDir 'authorized_keys'
    $account = "$env:COMPUTERNAME\$sshUser"
    Set-RestrictedAcl -Path $sshUserDir -Accounts @("${account}:(F)", 'SYSTEM:(F)')
    $aclAccounts = @("${account}:(F)", 'SYSTEM:(F)')
}

$keyLine = $PublicKey.Trim()
$keys = @()
if (Test-Path $authorizedKeys) {
    $keys = @(Get-Content -LiteralPath $authorizedKeys -ErrorAction SilentlyContinue)
}
if ($keys -notcontains $keyLine) {
    Add-Content -LiteralPath $authorizedKeys -Value $keyLine -Encoding ascii
}
Set-RestrictedAcl -Path $authorizedKeys -Accounts $aclAccounts

# Replace only this script's managed Match block. Other sshd settings are kept.
$markerStart = '# BEGIN Mindarchy Parallels SSH'
$markerEnd = '# END Mindarchy Parallels SSH'
$config = Get-Content -LiteralPath $configPath -Raw
$escapedStart = [regex]::Escape($markerStart)
$escapedEnd = [regex]::Escape($markerEnd)
$config = [regex]::Replace(
    $config,
    "(?ms)^$escapedStart\r?\n.*?^$escapedEnd\r?\n?",
    '')
$matchBlock = @"
$markerStart
Match User $sshUser
    PubkeyAuthentication yes
    PasswordAuthentication no
$markerEnd
"@
$config = $config.TrimEnd() + "`r`n`r`n" + $matchBlock.Trim() + "`r`n"
Set-Content -LiteralPath $configPath -Value $config -Encoding ascii

# Restrict SSH to the one trusted client. The built-in OpenSSH rule may be
# created during feature installation; scope it instead of leaving it broad.
$firewallRule = Get-NetFirewallRule -Name 'OpenSSH-Server-In-TCP' -ErrorAction SilentlyContinue
if ($firewallRule) {
    Set-NetFirewallRule -Name 'OpenSSH-Server-In-TCP' -Enabled True -Profile Any `
        -RemoteAddress $TrustedClientAddress -Direction Inbound -Action Allow | Out-Null
} else {
    New-NetFirewallRule -Name 'Mindarchy-OpenSSH-Server-In-TCP' `
        -DisplayName 'Mindarchy remote build access (OpenSSH)' `
        -Enabled True -Profile Any -Direction Inbound -Action Allow `
        -Protocol TCP -LocalPort 22 -RemoteAddress $TrustedClientAddress | Out-Null
}

$sshdService = Get-Service -Name sshd -ErrorAction SilentlyContinue
if (-not $sshdService) {
    throw 'OpenSSH Server is installed, but the sshd service was not registered.'
}
Set-Service -Name sshd -StartupType Automatic
& $sshd -t -f $configPath
if ($LASTEXITCODE -ne 0) {
    throw 'sshd_config validation failed. Review the configuration before connecting.'
}
Restart-Service -Name sshd -Force

$tcp = Test-NetConnection -ComputerName 127.0.0.1 -Port 22 -WarningAction SilentlyContinue
if (-not $tcp.TcpTestSucceeded) {
    throw 'sshd started, but TCP port 22 did not pass the local connection check.'
}

$addresses = @(Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue |
    Where-Object { $_.IPAddress -ne '127.0.0.1' -and $_.AddressState -eq 'Preferred' } |
    Select-Object -ExpandProperty IPAddress -Unique)
$hostKey = Join-Path $sshRoot 'ssh_host_ed25519_key.pub'
$fingerprint = if (Test-Path $hostKey) {
    (& (Join-Path $env:WINDIR 'System32\OpenSSH\ssh-keygen.exe') -lf $hostKey 2>$null | Out-String).Trim()
} else {
    'Host-key fingerprint unavailable; check the OpenSSH event log.'
}

Write-Host ''
Write-Host 'OpenSSH is ready for key-based remote commands.' -ForegroundColor Green
Write-Host "Windows SSH user: $sshUser"
Write-Host "Allowed client IP: $TrustedClientAddress"
Write-Host "Windows IPv4 address(es): $($addresses -join ', ')"
Write-Host "Host key fingerprint: $fingerprint"
Write-Host 'From the trusted Mac, connect with:'
Write-Host "  ssh -i ~/.ssh/mindarchy-parallels -o IdentitiesOnly=yes $sshUser@<WINDOWS-IP>"
Write-Host 'Then remote PowerShell commands can be run as:'
Write-Host "  ssh -i ~/.ssh/mindarchy-parallels -o IdentitiesOnly=yes $sshUser@<WINDOWS-IP> powershell.exe -NoProfile -Command Get-Date"
Write-Host 'WinRM is not enabled by this script.'
