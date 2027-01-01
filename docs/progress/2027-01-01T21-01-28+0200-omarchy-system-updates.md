# Mindarchy 0.1.17 and Omarchy system updates

## Initial Prompt

Only the official Omarchy repository package. Keep GitHub downloads self-updating.

Can we get the updater to check the official omarchy packages and propose an update that is done through pacman or something built-in?

## Plan

Separate the two update paths at build time, show a pending package upgrade in Mindarchy, and require confirmation before opening Omarchy’s system updater. Test both builds on ARM64 and x86-64, release the standalone packages, and update the Omarchy submission and reviewer discussion.

## Next Steps

Omarchy maintainers can approve the fork workflows and review [omacom/omarchy-pkgs#7006](https://github.com/omacom/omarchy-pkgs/pull/7006). The repository package still needs approval and publication. Standalone downloads remain available from GitHub.

## Implementation Summary

Published [Mindarchy 0.1.17](https://github.com/kangu/mindarchy/releases/tag/v0.1.17) and verified both downloads on the [Mindarchy website](https://mindarchy.xyz). Both standalone packages retain the GitHub updater. The previous updater selected the matching asset on each architecture and verified its size and checksum.

The Omarchy recipe enables `MINDARCHY_OMARCHY_UPDATES`. This excludes the GitHub updater and installer from the executable. At startup and every 15 minutes, Mindarchy reads pacman’s local upgrade plan. A pending `omarchy/mindarchy` package shows its version in the branch outline, toolbar or Welcome screen. **Later** closes the prompt. **Open system updater** opens Omarchy’s interactive full system update.

Built and tested both packages on native ARM64 and emulated x86-64. The standalone packages passed 20 fast and critical tests each, the repository packages passed 21 each, and all four passed the desktop menu check. Pacman upgraded the standalone package to `0.1.17-2` and verified all 96 installed files on both architectures. Both installations rendered a thumbnail and preserved the sample map after removal.

In a separate ARM64 test, the installed app detected a signed local rebuild. Dismissing the prompt launched nothing. Confirming it called the terminal launcher once as a regular user. After pacman verified and installed the rebuild, the notice disappeared at the next check with the map still open.

Updated the [Omarchy recipe](https://github.com/omacom/omarchy-pkgs/pull/7006/commits/0a37b5605afba5ff0af9a2d38ee641994756a6b9) and [replied with screenshots](https://github.com/omacom/omarchy-pkgs/pull/7006#issuecomment-8288551768). The canvas test fixes now ship upstream. The recipe retains Qt rebuild tracking and the release watcher recognized 0.1.17. All 128 repository self-tests, 164 workflow tests and 12 build-isolation checks passed locally.
