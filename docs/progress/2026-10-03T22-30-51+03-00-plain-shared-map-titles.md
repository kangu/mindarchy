# Plain shared-map titles

## Initial Prompt
When I set up sharing for share.mindarchy.xyz, the Shared maps screen displays raw Qt HTML in a recent map title (attached screenshot).

## Plan Followed
1. Trace recent shared-map title storage and rendering.
2. Reproduce with a rich root-node title in a coordinator regression test.
3. Convert rich titles to plain text before saving and when reading recent/server summaries, including previously cached entries.
4. Build and run fast checks; attempt a graceful restart preserving unsaved sessions.

## Proposed Next Steps
Close the current application after preserving your session, then launch build-macos/mindarchy.app to use the fix. Include this fix in the next release package; the existing 0.1.10 installer has not been rebuilt.

## Implementation Summary
- Root cause: recordRecentSharedMap used the root node’s raw rich-text HTML when the server summary lacked a name; WelcomeScreen correctly displayed that value as plain text.
- Added Qt QTextDocument conversion for rich titles, with HTML entities decoded and whitespace simplified. Plain titles remain plain.
- Normalize newly persisted recent titles and titles read from existing recent history (JSON and legacy QVariantList) and server summaries.
- Added recentSharedMapTitleUsesPlainRootText regression: failed with raw HTML before implementation, passed after.
- Validation: python3 scripts/dev.py build passed; python3 scripts/dev.py check passed all 16 fast suites; git diff --check passed.
- Graceful application quit via AppleScript returned User cancelled (-128). Did not force terminate or launch a second instance. Updated build is ready, but the running release build has not been replaced.
- Changed src/collaboration/sharecoordinator.cpp and tests/sharecoordinator_test.cpp; preserved existing unrelated changes. No native window tests or release packaging ran.
