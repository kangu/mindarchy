# Recovery and pan rendering caches

## Initial Prompt

Continue with the remaining optimizations. Profile the recovery saves and cache the branch geometry and text textures so we can get rid of the remaining hitches when panning.

## Plan Followed

1. Measure recovery checkpoint cost on a copy of Daily Tasks and a generated 10,000-node map; isolate camera-only writes from draft/content changes.
2. Defer camera-only snapshots until 300ms after movement stops, retaining the fixed content/draft checkpoint cadence and forced quit checkpoint.
3. Give artistic connectors and underline trunks stable geometry identities; retain CPU paths and render-thread mesh/texture nodes across viewport culling with inactive LRU eviction.
4. Verify painter order, invalidation, cache ownership, eviction, and recovery behavior with focused regression tests.
5. Compare equivalent release Metal pan workloads with the real recovery timer, review lifetime/correctness, fix dense-map cache churn, then rebuild and restart once.

## Proposed Next Steps

- Evaluate normal trackpad panning in the updated app. First-visit rasterization/uploads and synchronous content snapshots remain possible sources of stalls.
- If stalls remain, correlate native input/frame traces with those events before introducing asynchronous serialization or a label preparation queue.
- Build/install the Mindarchy handoff CLI in ./bin to enable future coding-session handoffs; that required path is currently absent.

## Implementation Summary

- Camera-only recovery writes wait for a 300ms idle period. Content changes and in-progress drafts retain their fixed checkpoint cadence; quit explicitly persists the latest viewport. Atomic recovery format is unchanged. A crash during continuous panning may restore an earlier camera position.
- Artistic branch and underline meshes retain stable keys and tessellated scene nodes. Culled text textures remain reusable. Existing text/style/image/zoom/edit/focus invalidation is preserved, as is painter order.
- CPU paths use 2 MiB/1,024-entry budgets per connector/trunk cache; meshes use 32 MiB/2,048 entries; text textures use 64 MiB/1,200 entries. Active geometry is exempt, with inactive entries evicted first. Memory estimates exclude driver overhead.
- Focused code review caught active CPU entries being evicted in dense views. The new 1,400-node regression failed with 375 unnecessary geometry-key replacements on unchanged refresh, then passed after active-entry retention.
- Recovery probe p95 during panning: Daily Tasks 2.836ms to 0.015ms; 10,000 nodes 117.647ms to 0.057ms. These after values measure skipped camera-only saves, not faster serialization.
- Matched 10,000-node Metal runs: worst frame 139.727ms to 24.365ms; frames above 25ms fell from 5 to 0. Daily Tasks branch tessellations fell from roughly 25,000 to 887, and texture creations from about 210 to 54. Daily Tasks total frame timing varied and did not consistently improve across short runs; universally hitch-free performance is not established.
- Detailed measurements, methodology, reproducible recovery probe and temporary frame instrumentation patch are in docs/performance/2026-10-15-pan-caches/README.md. Diagnostic main.cpp changes were removed and its exact pre-task contents verified.
- Final python3 scripts/dev.py build passed (22.4s). Final python3 scripts/dev.py check passed all 18 fast/offscreen suites (26.3s including build). Three targeted offscreen recovery cases passed, including idle camera persistence, draft/quit persistence and save-failure behavior. git diff --check passed.
- Cache tests cover retained ordering, culling/reuse, active-entry retention, eviction, scene teardown, exactly-once texture destruction and style/detail invalidation. Existing unrelated font-alias and UpdateDialog palette-binding warnings remain.
- Backed up the session, quit the old app normally, verified process exit, launched the latest build from build-macos/mindarchy.app and reopened Daily Tasks from the welcome screen. No native-window suites or installer packaging were run. No handoff was sent because ./bin/mindarchy-handoff is absent.
