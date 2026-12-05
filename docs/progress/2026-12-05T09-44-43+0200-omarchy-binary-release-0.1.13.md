# Omarchy binary release 0.1.13

## Initial Prompt

“I want you to build the latest 0.1.13 for omarchy as well and update the github release to include those binaries. The end goal is for an omarchy machine to be able to point an agent to that repository and be able to immediately install the binary version of mindarchy”

“Use the kepler omarhy machine if you need to do anything natively there”

## Plan Followed

1. Resolve the public tag, compare its source archive with the git commit, and inventory the published macOS assets.
2. Build the two Linux executables through CMake and makepkg for generic x86_64. Run the release checks and exercise an installed package.
3. Diagnose the Linux application menu failure, package the Qt compatibility fix, and rerun the release and menu tests.
4. Upload the package, refresh the release notes and both manifests, and publish binary installation instructions on the default branch.
5. Retrieve the public README anonymously and execute its install block in a clean x86_64 environment backed by the stable Omarchy mirror.

## Proposed Next Steps

An agent on x86_64 Omarchy can now install the prebuilt release by following **Install the Omarchy binary** in the [repository README](https://github.com/kangu/mindarchy#install-the-omarchy-binary). An interactive Hyprland smoke test on Kepler remains optional.

## Implementation Summary

- Added `mindarchy-0.1.13-1-x86_64.pkg.tar.zst` (19,548,548 bytes) to the existing [v0.1.13 GitHub release](https://github.com/kangu/mindarchy/releases/tag/v0.1.13). SHA-256 is `ad4d5038e5d540393e569b12d74b4aea921521bf00aa33d574cc1d1c93e3b562`. The workspace copy is in `artifacts/omarchy/`.
- Compared all 783 entries in the tagged GitHub archive to commit `d090c4d2de0c613fc278417a5896cbec181c76eb`. The refreshed PKGBUILD pins the archive, applies a checksum-verified patch to qualify Linux submenu registration and guard the presence binding during shutdown, builds in standard C++20 mode, and records the Qt 6.12 runtime ABI requirement. The package installs both `mindarchy` and `mindarchy-handoff`.
- All 18 Linux release checks passed. The dedicated menu regression failed on the original tagged QML with zero submenus and passed with the expected three after the packaging patch. All 19 GitHub publisher unit tests passed.
- Updated the public default branch in commit `e1945f871259a418be8df1b20cd4585f7f38c993`. The README gives a checksum-verified binary install and launch instructions. Both existing macOS installer IDs and digests were verified against the public latest release after the upload, along with the updated SHA256SUMS and release-assets.json.
- Tested the public README block verbatim as a non-root user with sudo in a fresh x86_64 Arch Linux container using Omarchy’s stable core/extra mirror. The test accepted pacman’s install prompt. The download checksum passed, pacman resolved dependencies and reported `mindarchy 0.1.13-1` with all 41 files present. Verified both binaries’ library linkage, the launcher, MIME and thumbnailer entries, nine icon sizes, an offscreen GUI startup, and a real PNG render of Welcome.omm. The installed app reported `Mindarchy 0.1.13`.
- Kepler required interactive Tailscale SSH authorization. Build and validation used isolated x86_64 containers, with no install on Kepler or live Hyprland session. The published Linux architecture is x86_64.
