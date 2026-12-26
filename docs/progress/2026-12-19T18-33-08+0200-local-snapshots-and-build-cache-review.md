# Local snapshot cleanup and build cache review

## Initial Prompt

Let's clean up the local Time Machine snapshots as well so we can actually reclaim that space.

What else can we clean up from this repository that's not necessarily needed.

## Plan Followed

1. Check the backup status, snapshots and free space on the data volume.
2. Remove the two local Time Machine snapshots and check the remaining snapshots and available space.
3. Review repository sizes, Git tracking and build script references to identify optional cleanup candidates.

## Proposed Next Steps

Removing the release build caches, Windows builds and two older experiment builds would reduce the checkout by about 2.14 GiB. Keep the default macOS development build for incremental compilation.

## Implementation Summary

- Removed the December 18 and 19 local Time Machine snapshots. Verified that the data volume has no snapshots left and the macOS update snapshot remains.
- APFS free space increased from 20.2 GB to 61.4 GB, a gain of approximately 41.2 GB.
- Identified five untracked build directories totaling 2,244,148 KiB. No repository builds or release packages were removed in this pass.
