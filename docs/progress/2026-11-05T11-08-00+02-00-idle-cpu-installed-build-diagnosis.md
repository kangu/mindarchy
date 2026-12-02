# Idle CPU diagnosis

## Initial Prompt
Check the current running Mindarchy process: about 15% CPU while idle. Can this be improved?

## Plan Followed
Identify the actual running binary, take a five-second native CPU sample without restarting it, correlate hot stacks with current source, and rebuild/check the existing fix.

## Proposed Next Steps
Quit the installed app normally and launch build-macos/mindarchy.app. Re-measure idle CPU on that binary before claiming a numerical improvement. Update the installed distribution through the normal release workflow afterward.

## Implementation Summary
The running process is the installed 0.1.11 app, not the development bundle. One ps observation showed 24% CPU. In the five-second native sample, 2,281 of 3,228 main-thread samples passed through MacApplication::saveTabs, with synchronous preferences and window-placement writes prominent below it. This identifies repeated persistence work as the dominant sampled activity rather than rendering.

Current source already compares an in-memory tab snapshot every 500ms and skips saveTabs when unchanged. An earlier progress report documents this exact installed-build mismatch. No additional application changes were necessary. Existing unrelated source modifications were preserved. Raw samples remain outside the repository to avoid adding personal process data.

The normal development build passed. App-control tools are unavailable in this session, so the installed process was left running to protect open edits. Post-restart CPU improvement has not yet been measured. No installer packaging or native-window suites were run.

Validation: dev.py check passed 17 of 18 suites. The sharing-settings restart test failed: its child read localhost rather than the custom test URL. This is unrelated to the measured idle settings-write path and remains unresolved; the build is not described as fully validated.
