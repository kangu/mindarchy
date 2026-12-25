# Space and Omarchy themes

## Initial Prompt

Based on the lightspeed theme from mindarchy-website, produce 5 additional high quality themes for the mindarchy app. evaluate getting extra connection points other than branches to match the space theme

Follow-up: let's also bring in all the omarchy theme variants and have them available as themes inside mindarchy

## Plan Followed

1. Read the website's Lightspeed palette, fonts and scene, and the app's theme, connection, preview and sharing code.
2. Add five space themes with bundled fonts from the pinned Google Fonts revision.
3. Evaluate connection points by building three styles in the existing connection system, and record the alternatives.
4. Derive the Omarchy variants from their `colors.toml` files with contrast checks, and add a collection menu to the theme picker.
5. Check the software renderer, a real GPU backend, all layouts, tests and the Go validator.

## Proposed Next Steps

- Deploy the sharing server before releasing the app. The current server rejects the new names.
- Consider giving relationship lines the same docks, since they still run between topic centers.
- Rename the variable `linux` in `tests/updater_test.cpp`. GCC predefines that name, so `dev.py check` cannot compile on Linux.
- Investigate `inlineEditingAcrossThemes`, which fails on Linux before and after this work.

## Implementation Summary

- Added Lightspeed, Red Giant, Nebula, Aurora and Moonbase, each with its own font and suggested connection.
- Added Light beam, Orbit and Flight path connections. They attach at visible points beside each topic.
- Added 23 Omarchy variants. Tokyo Night was already present as Omarchy and is now labeled that way. Anduril Bluechip is hardware-only and was left out.
- Added a collection menu to the theme picker, sample maps, documentation and matching server validation. A test keeps the app and server lists equal.
- Fixed GPU blending of translucent canvas colors, which made glows solid white and completed-task frames too bright.
- Engine, preview, canvas, sharing and backend tests passed, along with the critical UI workflow and theme UI cases. The two existing Linux problems listed above remain. Mindarchy was not running, so nothing was restarted.
