Initial Prompt
Proceed implementing safeguards 1 and 3: validate saves/recovery writes and reject/roll back invalid structural edits.

Plan
1. Add failing persistence and edit-rollback regression tests.
2. Implement one structural validator for root identity, parent/child agreement, reachability, cycles, depth, node identity/count, and relationship endpoints.
3. Guard document and recovery persistence before opening output files; reject invalid historical states; retain pre-command state and undo/redo history for rollback before layout publishes changes.
4. Check multi-pass commands, imports, remote projections and handoff paths; run fast suites, rebuild and restart the development app.

Implementation Summary
Added a layout-independent structural validator in src/engine.cpp. Both Engine::save and Engine::saveRecovery reject invalid graphs before opening output files, preserving existing documents, snapshots, document paths and saved baselines.

Each checkpoint retains its starting Engine::State and undo/redo stacks. rebuild validates before traversing the graph or publishing layout/changed signals. An invalid graph restores the pre-command state and history and reports an error. The rollback checkpoint survives intermediate layout passes of the same command. Undo/redo validate historical targets before changing history. restore validates incoming states; structural bool-returning paths propagate rejected rebuilds. Remote projection is validated before acceptance and captures rollback history before rebasing local history.

Validation
The original save test and detached-root rollback test failed before implementation. All 18 fast/offscreen CTest suites passed. Targeted coverage passed 16 QtTest results including setup/cleanup: ten invalid graph cases, persistence protection, invalid undo/redo rejection, multi-pass rollback, and a sequence of add/split/move/paste/delete/undo/redo commands whose results reopen successfully. git diff --check passed. The macOS development build completed, and the rebuilt process reopened My InduX Map successfully after quitting the installed process through the normal session-preserving flow.

Next Steps
Include these source changes in the next distributed release. The active process is the build-macos development app; no installer packaging or deployment was performed. Replacing implicit node-inserting reads and adding operation-history diagnostics were not part of this requested change.
