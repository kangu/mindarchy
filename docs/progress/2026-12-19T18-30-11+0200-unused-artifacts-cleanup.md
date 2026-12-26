# Unused artifacts cleanup

## Initial Prompt

Let's clean up aggresively the artefacts from /Users/radu/Projects/mindmap-blue/qt-prototype/artifacts which we're not using anymore

## Plan Followed

1. Measure the directory and check tracked files, running processes, release records and current build dependencies.
2. Remove the obsolete Qt cache and superseded local packages while keeping the newest local Windows and Omarchy binaries, source files and verification evidence.
3. Verify retained files, installer checksums, Git status and disk usage.

## Proposed Next Steps

Use `scripts/bootstrap-windows-qt.ps1` for future Windows Qt setup. Historical VM jobs that explicitly reference the deleted cache would require a fresh SDK before replay.

## Implementation Summary

- Reduced `artifacts/` from 3,739,044 KiB to 129,056 KiB (126 MiB), a reduction of 3.44 GiB or 96.55%.
- Deleted the old Windows Qt SDK and archives, macOS 0.1.0 and 0.1.6 app bundles and packages, duplicate 0.1.6 release outputs, the Windows 0.1.9 installer and older Omarchy packages.
- Verified unchanged contents for 382 retained files excluding Finder metadata, including all 47 tracked files. Checked Windows 0.1.11 x64 and Omarchy 0.1.13 x86_64 and aarch64 against recorded SHA-256 digests.
- The volume still reported about 19 GiB free. Two purgeable Time Machine snapshots may retain deleted blocks. Both were left intact.
- No application files changed. No rebuild or restart was needed.
