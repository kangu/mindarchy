Initial Prompt
Open My InduX Map.omm from Finder instead of falling back to Welcome.

Plan
1. Inspect Finder association, app startup forwarding, and the affected document.
2. Back up and repair the document without removing nodes.
3. Add regression tests for opening failures; fix error presentation and macOS forwarding order.
4. Build, run fast checks, and verify Finder and secondary-process opening.

Implementation Summary
The document contained 192 nodes in two otherwise-consistent rooted trees. Root 143 was detached (parent -1). Created a byte-for-byte backup beside the map, then attached node 143 beneath root 1. The repaired document rendered successfully and Finder opened it in /Applications/Mindarchy.app. The original backup is My InduX Map.omm.backup-before-root-repair-20261015T135023.

External file-open failures now surface the filename and actual error in Welcome, retaining existing work. Cleared stale errors before loading another document. Moved collection of Cocoa file-open events before single-instance forwarding so secondary app copies carry the requested path rather than forwarding an empty launch.

Validation
New offscreen regression cases failed before the fix and passed afterward: startup, existing Welcome, and existing edited document. Associated-file launch, separate-window opening and existing tab-group checks passed (8 test results including setup/cleanup). All 18 fast suites passed. Incremental app build passed. Finder double-click opened the repaired document. Launching the rebuilt app as a second instance while Welcome was active brought My InduX Map to the foreground. The installed app remains open; source fixes are built in build-macos and not packaged into /Applications. A later calendar entry change in the live file was retained.

Next Steps
Include the source fixes in the next distributed release. Retain the original map backup until the recovered hierarchy is reviewed. Investigate the historical edit that detached the branch if it recurs.
