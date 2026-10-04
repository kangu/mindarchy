<#
.SYNOPSIS
  Run and diagnose a Mindarchy Windows release build.

.DESCRIPTION
  Step-by-step release wrapper for scripts/release-windows.ps1. It checks the
  Windows build prerequisites, records machine and source details, streams all
  release output into a timestamped log, and writes a build manifest after the
  installer and checksum have been verified.

.EXAMPLE
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\prepare-release-windows.ps1 `
    -Version 0.1.9 `
    -QtDir 'C:\Qt\6.11.2\msvc2022_64' `
    -InnoCompiler 'C:\Program Files (x86)\Inno Setup 7\ISCC.exe'

.NOTES
  Run from a complete Mindarchy repository checkout on Windows. Required:
  Visual Studio 2022 C++ x64 tools, CMake, Ninja, Qt 6.11.2 MSVC 2022 x64,
  including Qt WebSockets, and Inno Setup 7. This script does not install prerequisites or publish/tag
  a release. It keeps build logs and reports under dist\windows\<version>\.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version,
    [string]$QtDir = $env:MINDARCHY_QT_DIR,
    [string]$InnoCompiler = $env:MINDARCHY_INNO_COMPILER,
    [string]$BuildDir,
    [switch]$SkipTests,
    [switch]$FullTests
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$releaseScript = Join-Path $PSScriptRoot 'release-windows.ps1'
$runId = (Get-Date).ToUniversalTime().ToString('yyyyMMddTHHmmssfffZ')
$runDir = Join-Path $repo (Join-Path "dist\windows\$Version" $runId)
$logPath = Join-Path $runDir 'release.log'
$transcriptPath = Join-Path $runDir 'transcript.log'
$metadataPath = Join-Path $runDir "build-info-$Version.json"
$failurePath = Join-Path $runDir 'failure.txt'
$sourceRepo = $repo
$buildRepo = $repo
$sourceWasUnc = $repo.StartsWith('\\')
$transcriptStarted = $false
$currentStep = 'initialization'

New-Item -ItemType Directory -Force $runDir | Out-Null

function Write-Log {
    param([Parameter(Mandatory=$true)][string]$Message)
    $line = '{0} {1}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss.fff K'), $Message
    Add-Content -LiteralPath $logPath -Value $line -Encoding UTF8
    Write-Host $line
}

function Resolve-QtRoot {
    param([string]$Requested)
    $candidates = @()
    if ($Requested) { $candidates += $Requested }
    $candidates += @(
        'C:\Qt\6.11.2\msvc2022_64',
        'C:\MindarchyBuild\Qt\6.11.2\msvc2022_64'
    )
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path -LiteralPath (Join-Path $candidate 'bin\windeployqt.exe'))) {
            return [IO.Path]::GetFullPath($candidate)
        }
    }
    return $null
}

function Resolve-InnoCompiler {
    param([string]$Requested)
    $candidates = @()
    if ($Requested) { $candidates += $Requested }
    $candidates += @(
        (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 7\ISCC.exe'),
        (Join-Path $env:ProgramFiles 'Inno Setup 7\ISCC.exe')
    )
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path -LiteralPath $candidate)) {
            return [IO.Path]::GetFullPath($candidate)
        }
    }
    return $null
}

try {
    Start-Transcript -Path $transcriptPath -Force | Out-Null
    $transcriptStarted = $true
    Write-Log "Mindarchy Windows release preparation started. Version=$Version"
    Write-Log "Repository=$repo"
    Write-Log "RunDirectory=$runDir"
    Write-Log "PowerShell=$($PSVersionTable.PSVersion); Edition=$($PSVersionTable.PSEdition)"

    # CMake/Ninja can invoke cmd.exe during compiler probes. A UNC current
    # directory makes cmd.exe fall back to C:\Windows, which breaks those
    # probes. Stage shared checkouts to a fresh local NTFS directory first.
    if ($sourceWasUnc) {
        $currentStep = 'stage UNC checkout on local disk'
        Set-Location -LiteralPath ($env:SystemDrive + '\')
        $buildRepo = Join-Path $env:TEMP (Join-Path 'Mindarchy-Windows-Release' (Join-Path $runId 'source'))
        New-Item -ItemType Directory -Force $buildRepo | Out-Null
        $sourceDirectories = @(Get-ChildItem -LiteralPath $sourceRepo -Directory -Force -ErrorAction Stop)
        $excludedDirectories = @($sourceDirectories | Where-Object {
            $_.Name -eq '.git' -or $_.Name -in @('.worktrees','artifacts','dist','Testing') -or $_.Name -like 'build*'
        } | ForEach-Object { $_.FullName })
        $excludedFiles = @()
        $gitFile = Join-Path $sourceRepo '.git'
        if (Test-Path -LiteralPath $gitFile -PathType Leaf) { $excludedFiles += $gitFile }
        $robocopyArgs = @($sourceRepo, $buildRepo, '/E', '/FFT', '/R:2', '/W:2', '/COPY:DAT', '/DCOPY:DAT', '/XJ')
        if ($excludedDirectories.Count -gt 0) { $robocopyArgs += @('/XD') + $excludedDirectories }
        if ($excludedFiles.Count -gt 0) { $robocopyArgs += @('/XF') + $excludedFiles }
        Write-Log "STEP START: stage source locally; Source=$sourceRepo; Destination=$buildRepo"
        Write-Log ('Command: robocopy.exe ' + ($robocopyArgs -join ' '))
        & robocopy.exe @robocopyArgs 2>&1 | ForEach-Object {
            $line = $_.ToString()
            Add-Content -LiteralPath $logPath -Value ('{0} ROBOCOPY {1}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss.fff K'), $line) -Encoding UTF8
            Write-Host $line
        }
        $robocopyExitCode = $LASTEXITCODE
        Write-Log "STEP END: robocopy exit code=$robocopyExitCode (codes 0-7 mean success)"
        if ($robocopyExitCode -ge 8) { throw "Source staging failed: robocopy exit code $robocopyExitCode" }
        foreach ($requiredFile in @('CMakeLists.txt','scripts\release-windows.ps1','packaging\windows\mindarchy.iss')) {
            if (!(Test-Path -LiteralPath (Join-Path $buildRepo $requiredFile))) {
                throw "Source staging did not produce required file: $(Join-Path $buildRepo $requiredFile)"
            }
        }
        $releaseScript = Join-Path $buildRepo 'scripts\release-windows.ps1'
        Write-Log "BuildSource=$buildRepo"
    } else {
        Write-Log "BuildSource=$buildRepo (already on a local filesystem)"
    }

    $os = Get-CimInstance Win32_OperatingSystem
    Write-Log "OperatingSystem=$($os.Caption); Version=$($os.Version); Build=$($os.BuildNumber)"
    Write-Log "ProcessArchitecture=$env:PROCESSOR_ARCHITECTURE; OSArchitecture=$($os.OSArchitecture)"

    $gitCommand = Get-Command git.exe -ErrorAction SilentlyContinue
    $gitCommit = 'unavailable'
    $gitDirty = $null
    if ($gitCommand) {
        Push-Location $repo
        try {
            $gitCommit = (& git rev-parse HEAD 2>&1 | Out-String).Trim()
            $gitDirty = [bool]((& git status --porcelain 2>&1 | Out-String).Trim())
            Write-Log "Git=$($gitCommand.Source); Commit=$gitCommit; WorkingTreeDirty=$gitDirty"
            (& git status --short 2>&1) | ForEach-Object { Write-Log "GitStatus $_" }
        } finally { Pop-Location }
    } else {
        Write-Log 'Git was not found in PATH; source revision and dirty state will be unavailable.'
    }

    $QtDir = Resolve-QtRoot $QtDir
    $InnoCompiler = Resolve-InnoCompiler $InnoCompiler
    Write-Log "QtDir=$(if ($QtDir) { $QtDir } else { '<not found>' })"
    Write-Log "InnoCompiler=$(if ($InnoCompiler) { $InnoCompiler } else { '<not found>' })"

    $vswhereCandidates = @(
        (Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'),
        (Join-Path $env:ProgramFiles 'Microsoft Visual Studio\Installer\vswhere.exe')
    )
    $vswhere = $vswhereCandidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    $vsInstall = $null
    if ($vswhere) {
        $vsInstall = (& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>&1 | Out-String).Trim()
        Write-Log "VSWhere=$vswhere; VCInstall=$vsInstall"
        if (!$vsInstall) { $vsInstall = $null }
    } else {
        Write-Log 'vswhere.exe was not found in the standard Visual Studio Installer locations.'
    }

    if ($vsInstall) {
        $vsCMakeRoot = Join-Path $vsInstall 'Common7\IDE\CommonExtensions\Microsoft\CMake'
        $env:PATH = "$(Join-Path $vsCMakeRoot 'CMake\bin');$(Join-Path $vsCMakeRoot 'Ninja');$env:PATH"
    }

    foreach ($toolName in @('cmake.exe','ninja.exe','cl.exe')) {
        $tool = Get-Command $toolName -ErrorAction SilentlyContinue
        if ($tool) { Write-Log "Tool $toolName=$($tool.Source)" }
        else { Write-Log "Tool $toolName=NOT FOUND on the current PATH" }
    }
    $missing = @()
    if (!(Test-Path -LiteralPath $releaseScript)) { $missing += "Release script missing: $releaseScript" }
    if (!$QtDir) { $missing += 'Qt 6.11.2 MSVC 2022 x64 was not found. Pass -QtDir or set MINDARCHY_QT_DIR.' }
    if (!$InnoCompiler) { $missing += 'Inno Setup 7 ISCC.exe was not found. Pass -InnoCompiler or set MINDARCHY_INNO_COMPILER.' }
    if (!$vsInstall) { $missing += 'Visual Studio 2022 C++ x64 build tools were not found by vswhere.' }
    if ($QtDir -and !(Test-Path -LiteralPath (Join-Path $QtDir 'lib\cmake\Qt6WebSockets\Qt6WebSocketsConfig.cmake'))) {
        $missing += "Qt WebSockets is missing from $QtDir. Run scripts\bootstrap-windows-qt.ps1 -Destination '$QtDir', then rerun this script."
    }
    if (!(Get-Command cmake.exe -ErrorAction SilentlyContinue)) { $missing += 'CMake was not found on PATH.' }
    if (!(Get-Command ninja.exe -ErrorAction SilentlyContinue)) { $missing += 'Ninja was not found on PATH.' }
    if (!(Test-Path -LiteralPath (Join-Path $buildRepo 'CMakeLists.txt'))) { $missing += 'CMakeLists.txt is missing; run from a complete repository checkout.' }

    $licenseDir = if ($QtDir) { Join-Path $QtDir 'LICENSES' } else { $null }
    $licenseFallback = if ($QtDir) { Join-Path $QtDir '..\..\Licenses' } else { $null }
    if ($QtDir -and !(Test-Path -LiteralPath $licenseDir) -and !(Test-Path -LiteralPath $licenseFallback)) {
        $missing += "Qt license texts were not found under $QtDir\LICENSES or the Qt Licenses directory."
    }
    if ($QtDir -and !(Test-Path -LiteralPath (Join-Path $QtDir 'plugins\platforms\qoffscreen.dll'))) {
        $missing += "Qt's offscreen platform plugin is missing: $(Join-Path $QtDir 'plugins\platforms\qoffscreen.dll')"
    }

    if ($missing.Count -gt 0) {
        $currentStep = 'preflight'
        foreach ($problem in $missing) { Write-Log "PREFLIGHT ERROR: $problem" }
        throw "Preflight failed with $($missing.Count) issue(s). Install/configure the listed prerequisites, then rerun this script."
    }

    if (!$BuildDir) { $BuildDir = Join-Path $buildRepo 'build-windows' }
    $BuildDir = [IO.Path]::GetFullPath($BuildDir)
    if ($BuildDir.StartsWith('\\')) { throw "BuildDir must be local because CMake/Ninja cannot build from a UNC path: $BuildDir" }
    Write-Log "BuildDir=$BuildDir"
    $testProfile = if ($SkipTests) { 'skipped' } elseif ($FullTests) { 'full (all offscreen suites including extended UI; native desktop suites excluded)' } else { 'standard (fast offscreen tests and critical UI smoke; extended/native excluded)' }
    Write-Log "Tests=$testProfile"

    $currentStep = 'release build, tests, deployment and installer packaging'
    $releaseArgs = @(
        '-NoProfile',
        '-ExecutionPolicy', 'Bypass',
        '-File', $releaseScript,
        '-Version', $Version,
        '-QtDir', $QtDir,
        '-InnoCompiler', $InnoCompiler,
        '-BuildDir', $BuildDir
    )
    if ($SkipTests) { $releaseArgs += '-SkipTests' }
    if ($FullTests) { $releaseArgs += '-FullTests' }
    Write-Log "STEP START: $currentStep"
    $displayArgs = @($releaseArgs | ForEach-Object { '"' + ($_ -replace '"','\"') + '"' })
    Write-Log ('Command: powershell.exe ' + ($displayArgs -join ' '))

    $powershellExe = Join-Path $PSHOME 'powershell.exe'
    if (!(Test-Path -LiteralPath $powershellExe)) { $powershellExe = 'powershell.exe' }
    $previousErrorPreference = $ErrorActionPreference
    try {
        # Windows PowerShell 5.1 can promote native stderr to error records.
        # Keep the stream in the log and use the child's exit code as authority.
        $ErrorActionPreference = 'Continue'
        Push-Location -LiteralPath $buildRepo
        & $powershellExe @releaseArgs 2>&1 | ForEach-Object {
            $line = $_.ToString()
            Add-Content -LiteralPath $logPath -Value ('{0} BUILD {1}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss.fff K'), $line) -Encoding UTF8
            Write-Host $line
        }
        $releaseExitCode = $LASTEXITCODE
    } finally {
        if ((Get-Location).Path -eq $buildRepo) { Pop-Location }
        $ErrorActionPreference = $previousErrorPreference
    }
    Write-Log "STEP END: release process exit code=$releaseExitCode"
    if ($releaseExitCode -ne 0) { throw "release-windows.ps1 failed with exit code $releaseExitCode. See $logPath and $transcriptPath." }

    $builtArtifactDir = Join-Path $buildRepo 'artifacts\windows'
    $builtInstaller = Join-Path $builtArtifactDir "Mindarchy-$Version-windows-x64-setup.exe"
    $builtShaFile = Join-Path $builtArtifactDir 'SHA256.txt'
    if (!(Test-Path -LiteralPath $builtInstaller)) { throw "Release command succeeded but the installer is missing: $builtInstaller" }
    if (!(Test-Path -LiteralPath $builtShaFile)) { throw "Release command succeeded but its checksum file is missing: $builtShaFile" }
    $hash = (Get-FileHash -LiteralPath $builtInstaller -Algorithm SHA256).Hash
    $length = (Get-Item -LiteralPath $builtInstaller).Length
    if ($length -le 0) { throw 'Installer exists but is empty.' }
    $reportedHashMatch = [regex]::Match((Get-Content -LiteralPath $builtShaFile -Raw), '(?im)^\s*Hash\s*:\s*([0-9a-f]{64})\s*$')
    if (!$reportedHashMatch.Success) { throw "Could not read a SHA-256 value from $builtShaFile" }
    $reportedHash = $reportedHashMatch.Groups[1].Value.ToUpperInvariant()
    if ($reportedHash -ne $hash.ToUpperInvariant()) { throw "Checksum mismatch: installer=$hash; SHA256.txt=$reportedHash" }
    $installer = Join-Path $repo "artifacts\windows\Mindarchy-$Version-windows-x64-setup.exe"
    $shaFile = Join-Path $repo 'artifacts\windows\SHA256.txt'
    Write-Log "Installer=$installer"
    Write-Log "InstallerSizeBytes=$length"
    Write-Log "InstallerSHA256=$hash"
    Write-Log "ChecksumVerification=passed"

    $testStatus = if ($SkipTests) { 'skipped' } elseif ($FullTests) { 'full-passed' } else { 'standard-passed' }
    $manifest = [ordered]@{
        Version = $Version
        BuiltAtUtc = (Get-Date).ToUniversalTime().ToString('o')
        OperatingSystem = $os.Caption
        OperatingSystemVersion = $os.Version
        OperatingSystemBuild = $os.BuildNumber
        ProcessArchitecture = $env:PROCESSOR_ARCHITECTURE
        OSArchitecture = $os.OSArchitecture
        GitCommit = $gitCommit
        GitDirty = $gitDirty
        QtDir = $QtDir
        VisualStudioInstall = $vsInstall
        InnoCompiler = $InnoCompiler
        Tests = $testStatus
        TestProfile = $testProfile
        Installer = $installer
        BuiltInstaller = $builtInstaller
        InstallerSizeBytes = $length
        InstallerSHA256 = $hash
        Log = $logPath
        Transcript = $transcriptPath
    }
    $manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $metadataPath -Encoding UTF8
    $localMetadataPath = Join-Path $builtArtifactDir "build-info-$Version.json"
    Copy-Item -LiteralPath $metadataPath -Destination $localMetadataPath -Force
    $artifactTargetDir = Join-Path $repo 'artifacts\windows'
    New-Item -ItemType Directory -Force $artifactTargetDir | Out-Null
    if ([IO.Path]::GetFullPath($builtArtifactDir).TrimEnd('\') -ne [IO.Path]::GetFullPath($artifactTargetDir).TrimEnd('\')) {
        $currentStep = 'copy verified release artifacts back to repository share'
        Write-Log "STEP START: copy release artifacts to $artifactTargetDir"
        Copy-Item -LiteralPath $builtInstaller,$builtShaFile,$localMetadataPath -Destination $artifactTargetDir -Force
        $copiedInstaller = Join-Path $artifactTargetDir (Split-Path -Leaf $builtInstaller)
        $copiedHash = (Get-FileHash -LiteralPath $copiedInstaller -Algorithm SHA256).Hash
        if ($copiedHash -ne $hash) { throw "Copied installer hash changed: expected=$hash actual=$copiedHash" }
        Write-Log "STEP END: copied installer verified; SHA256=$copiedHash"
    }
    Write-Log "BuildMetadata=$metadataPath"
    if (Test-Path -LiteralPath $shaFile) { Write-Log "ReleaseScriptChecksumFile=$shaFile" }
    Write-Log 'WINDOWS RELEASE BUILD PREPARED. No GitHub tag or publication was performed.'
    Write-Host "`nRelease installer: $installer"
    Write-Host "SHA-256: $hash"
    Write-Host "Build log: $logPath"
    Write-Host "Build metadata: $metadataPath"
} catch {
    $details = @(
        "FailedAtStep=$currentStep",
        "Error=$($_.Exception.Message)",
        "ScriptStack=$($_.ScriptStackTrace)",
        "Log=$logPath",
        "Transcript=$transcriptPath"
    ) -join [Environment]::NewLine
    try {
        Write-Log "FAILED at step '$currentStep': $($_.Exception.Message)"
        Set-Content -LiteralPath $failurePath -Value $details -Encoding UTF8
    } catch { Write-Error "Could not write failure details: $_" }
    Write-Host "Windows release preparation failed at '$currentStep'. Inspect:`n  $logPath`n  $transcriptPath`n  $failurePath" -ForegroundColor Red
    exit 1
} finally {
    if ($transcriptStarted) { Stop-Transcript | Out-Null }
}
