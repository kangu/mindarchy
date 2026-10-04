# Preparing a Windows release

The Windows release runner builds the x64 app, runs both CTest groups, deploys
Qt and MSVC runtime files, packages the installer, and checks its SHA-256. If
the repository is on a network share (including a Parallels `\\Mac\...` share),
it first stages the source under a fresh local `%TEMP%` directory so CMake,
Ninja, and MSVC compiler probes run on a local path. It copies verified release
artifacts back to the repository. It does not create a GitHub tag or publish.

## 1. Prepare Windows

Use a Windows 11 x64 or ARM64 machine with:

- Visual Studio 2022 Build Tools, including **Desktop development with C++**
  and the x64 MSVC toolchain.
- CMake and Ninja (the script can find the copies installed with Visual Studio).
- Qt 6.11.2 for **MSVC 2022 64-bit**, including Qt Quick, QML, SVG and shader
  tools, Qt WebSockets and Qt license texts. If Qt WebSockets is missing from
  an existing SDK, run the repository bootstrap script once from PowerShell:

  ```powershell
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\bootstrap-windows-qt.ps1 `
    -Destination 'C:\Qt\6.11.2\msvc2022_64'
  ```
- Inno Setup 7.
- A complete Mindarchy checkout at the source revision you intend to release.

The Windows installer is x64 even when the Windows host is ARM64. The build
script selects the x64 MSVC tools and requires the x64 Qt kit.

## 2. Open PowerShell in the repository

In File Explorer, open the repository folder, focus the address bar, type
`powershell`, and press Enter. Confirm the checkout is at the intended commit:

```powershell
git status --short
git rev-parse --short HEAD
```

For a release candidate, use the reviewed release source. The preparation
script records the commit and whether the checkout has local changes.

## 3. Run the logged preparation script

If Qt and Inno Setup are in their standard paths, run:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\prepare-release-windows.ps1 `
  -Version 0.1.9
```

Or specify their paths explicitly:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\prepare-release-windows.ps1 `
  -Version 0.1.9 `
  -QtDir 'C:\Qt\6.11.2\msvc2022_64' `
  -InnoCompiler 'C:\Program Files (x86)\Inno Setup 7\ISCC.exe'
```

The script performs a preflight, stages UNC checkouts locally when needed,
configures and builds Mindarchy in Release mode, runs the fast offscreen tests
and critical UI smoke check, stages Qt dependencies, creates the installer,
then checks the generated checksum. The long extended UI suite and native
desktop tests are excluded from this default build. Pass `-FullTests` to run
all offscreen CTest groups, including extended UI, when you want broader
validation. Native desktop tests remain available only through `python3 scripts/dev.py native`. The test profile is recorded in the log and build metadata. The
script stops at the first failed step and returns a non-zero exit code. Use
`-SkipTests` only for a local packaging investigation; such a build is marked
as tests skipped in its metadata and is not release-ready.

## 4. Inspect the result

Successful runs write:

- Installer: `artifacts\windows\Mindarchy-0.1.9-windows-x64-setup.exe`
- Checksum: `artifacts\windows\SHA256.txt`
- Build metadata: `artifacts\windows\build-info-0.1.9.json`
- Timestamped log, transcript, and metadata: `dist\windows\0.1.9\<run-id>\`

If the script stops, send the complete `release.log` and `failure.txt` from the
timestamped run folder, plus `transcript.log` if the error happened during
preflight. The log records tool discovery and the output/exit status for the
build, test, deployment, and installer commands.

Do not tag or publish until the installer, checksum verification, test result,
and metadata have been reviewed.
