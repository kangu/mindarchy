# macOS release cleanup

## Initial Prompt

Let's clean up dist/macos as well, keeping only the latest release.

## Plan Followed

1. Identify the latest local release and verify both installer checksums.
2. Remove the older version directories and compare the retained files with their original hashes and symlink targets.
3. Check disk usage and confirm that only the latest release remains.

## Proposed Next Steps

No further cleanup is needed under `dist/macos`.

## Implementation Summary

- Removed seven local release directories from 0.1.6 through 0.1.12, including the Intel build of 0.1.11. Only 0.1.13 for Apple silicon remains.
- Verified the PKG and DMG against SHA256SUMS and release.json. All 2,049 files and symlinks in the retained directory were unchanged.
- Reduced the directory by 2.88 GiB to 384 MiB. The volume still reported 19 GiB free immediately afterward.
- No tracked release files or installed applications changed.
