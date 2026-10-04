# Sharing server and remembered login persistence

## Initial Prompt
I want the default sharing server address to be https://share.mindarchy.xyz. Also I want any changes persisted, and if I login to an account, I want that to be persisted so the login is saved across application restarts.

## Plan Followed
1. Trace server settings, credential storage, startup restoration, and server switching.
2. Add regression checks for the HTTPS default, process restart persistence, and server switching preserving credentials.
3. Update the default and migrate the legacy hostname; explicitly flush server settings and release settings objects.
4. Preserve saved credentials when switching servers and restore the selected server’s saved login.
5. Build, run fast checks and targeted offscreen sharing tests, verify Keychain process persistence, and launch the latest macOS build.

## Proposed Next Steps
Sign in once if this installation has no saved login yet. Existing custom server selections remain respected. No further implementation steps are required for this task.

## Implementation Summary
- Default sharing address and preset now use https://share.mindarchy.xyz; the legacy bare default migrates automatically.
- Server selections explicitly sync to persistent settings, with scoped ownership of settings objects.
- Changing servers no longer deletes remembered credentials; it restores the selected server’s saved login. Explicit Sign out continues to forget credentials.
- Existing startup login restoration uses the OS credential vault, keeping passwords out of settings and map files.
- Added isolated settings/process restart and server-switch regressions; updated sharing UI expectations and remembered-login documentation.
- Before implementation, the HTTPS default and credential-preserving switch tests failed as expected. The process settings persistence test already passed; explicit flushing strengthens determinism.
- Validation: python3 scripts/dev.py build passed; python3 scripts/dev.py check passed all 16 fast suites; targeted offscreen shareLivesInDocumentToolbar and shareSignedInFlow passed; opt-in macOS Keychain separate-process persistence passed with synthetic test data removed afterward; git diff --check passed.
- Build environment: repaired the existing build directory’s stale macOS SDK cache path to the installed MacOSX.sdk. An overlapping targeted build produced a transient archive link error; the sequential rebuild and all final checks passed.
- No app instance was running at relaunch time; launched build-macos/mindarchy.app after validation.
- Preserved unrelated pre-existing working-tree changes. No packaging, signing, deployment, or visible test replay performed.
- Mindarchy handoff skipped because the skill’s required ./bin/mindarchy-handoff command is absent.
