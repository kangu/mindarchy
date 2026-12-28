# Mindarchy for the Omarchy package repository

## Initial Prompt

Let's look up the official omarchy repository and let's add the mindarchy app to it

## Plan

Confirm where Omarchy accepts new applications, check for an existing submission, and package the published Mindarchy release for both supported architectures. Verify the package, then submit it for maintainer review.

## Next Steps

Omarchy maintainers can approve the workflows and review [omacom/omarchy-pkgs#7006](https://github.com/omacom/omarchy-pkgs/pull/7006). Wait for publication before changing the installation instructions. Remove the package patch when a Mindarchy release includes the equivalent test setup for image drops, panning and camera focus.

## Implementation Summary

Submitted [Add Mindarchy 0.1.16](https://github.com/omacom/omarchy-pkgs/pull/7006) as an optional package for `aarch64` and `x86_64`. The recipe builds from a checksum-pinned archive and tracks stable GitHub releases. Package release `0.1.16-2` upgrades existing `0.1.16-1` downloads. It disables LTO to match the published builds after GCC 16.2.1 failed to link the x86_64 application with LTO enabled.

Added rebuild triggers for `qt6-base`, `qt6-declarative` and `qt6-websockets` after automated review. Verified the generated versions against both builds and confirmed that the rebuild tool leaves the package alone when those versions are unchanged.

A test-only patch finishes the initial layout before measuring image drops, panning and camera focus. Each of the three tests passed ten consecutive runs on native ARM64 and emulated x86_64. All 19 fast and critical tests plus the desktop menu check passed on each architecture. All 125 Omarchy repository self-tests and 14 rebuild-tool tests passed.

On both architectures, pacman upgraded the published package, verified 96 installed files and removed the package without changing the test map. Also verified the desktop entry, file association, thumbnail rendering, launcher icons and license notices.
