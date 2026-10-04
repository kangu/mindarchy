# Isolate sharing tests and launch latest application

## Initial Prompt
I don't see the latest changes in the app, and the new server address is not persisted.

## Plan Followed
1. Inspect installed/running build versions and the persisted server preference.
2. Trace sharing tests that mutate the production settings domain.
3. Isolate UI, coordinator, and application tests in temporary INI settings directories.
4. Restore the requested sharing server, run fast and targeted UI checks, and confirm the real setting remains unchanged.
5. Launch the latest application and verify its executable path and saved server setting.

## Proposed Next Steps
Use build-macos/mindarchy.app for current changes. The installed /Applications/Mindarchy.app and the 0.1.10 installer predate the latest shared-title fix; include that fix in the next packaged release.

## Implementation Summary
- Found installed executable timestamp 22:11 versus development build 22:29. No Mindarchy process was running when investigation began.
- Found production preference com.mindarchy.Mindarchy sharing.serverUrl set to http://share-test.local: sharing test fixtures were mutating the user's real settings.
- Added tests/testsettings.h to direct tests to a temporary INI directory for user and system settings. Applied before test execution in UiTest, ShareCoordinatorTest, and ApplicationTest. ShareSettingsTest already isolates its settings.
- Restored production sharing.serverUrl to https://share.mindarchy.xyz using macOS preferences API through defaults.
- Validation: dev.py check passed 16 fast suites; targeted offscreen shareSignedInFlow passed; real saved server remained https://share.mindarchy.xyz after both runs and after application launch; git diff --check passed.
- Launched latest build-macos/mindarchy.app and verified the running executable path. Latest shared-title and sharing persistence changes are now active in that process.
- No credentials read or modified. No running session required closing, no forced termination, no native tests, packaging, or installation performed. Preserved unrelated workspace changes.
