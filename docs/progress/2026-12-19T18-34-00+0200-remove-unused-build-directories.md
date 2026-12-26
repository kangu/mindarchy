# Remove unused build directories

## Initial Prompt

Remove the first five directories and preserve the active macOS development build, latest releases, Git history and source assets

## Plan Followed

1. Confirm the five directories contain ignored Mindarchy CMake builds and have no open files or tracked content.
2. Record Git references and checksums for the retained build, releases and source assets. Remove only the five specified directories.
3. Compare the retained files and Git state, and measure disk usage.

## Proposed Next Steps

No further cleanup is needed. The next release build will recreate the relevant cache.

## Implementation Summary

- Removed `build-release-macos`, `build-windows-debug`, `build-side-manual-placement`, `build-windows` and `build-layout-check`.
- Reclaimed 2.14 GiB of free space. The checkout shrank from 4.35 GiB to 2.21 GiB.
- Verified 4,199 files and symlinks under `build-macos`, `dist`, `artifacts`, `assets`, `src`, `qml` and `examples` were unchanged. Git references, stash entries and working tree status matched before this report was added.
- No application rebuild or restart was needed.
