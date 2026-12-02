# Large-map pan performance

## Initial Prompt

Investigate hitching while panning the larger Daily Tasks map, and optimize rendering so large maps maintain smooth frame rates.

## Plan Followed

1. Inspect the canvas refresh, scene graph, QML bindings, and saved map without modifying the user's source document.
2. Measure CPU viewport refreshes at 30%, 78%, and 120% zoom, then capture complete QML diagnostic-shell frames and CPU stacks at 78%.
3. Compare the real 129-node saved map with a 10,000-node synthetic map to expose scaling costs.
4. Move document-dependent work out of panning, reduce per-node allocation, and decouple rich-text analysis from camera bindings.
5. Re-measure identical 78% workloads, validate style/undo/structural invalidation and the split-sentence UI, rebuild, and restore the user's session.

## Proposed Next Steps

1. Profile actual trackpad input in the native document shell, especially one-second recovery snapshots. This path is not covered by the diagnostic shell benchmark.
2. Retain spatial chunks of branch meshes and GPU textures with a memory budget, updating only entering or dirty chunks.
3. Prepare text ahead of the viewport and budget texture uploads per frame; validate Retina zoom quality.
4. Add spatial indexing for node and connector bounds if scanning offscreen nodes again becomes material at larger scales.

## Implementation Summary

Implemented:
- Cache resolved node appearances and subtree reach on document changes, rather than every viewport refresh.
- Avoid eager full-node copies in rectangle lookup and node iteration.
- Classify branch style once per refresh instead of allocating style lists inside the node loop.
- Cache split-sentence eligibility separately from the camera-dependent QML binding.
- Add a regression test for style changes, undo, theme replacement, and growing branch geometry after caching.
- Preserve reproducible probes, temporary diagnostic patch, measurements, and analysis under `docs/performance/2026-10-15-pan-profile/`.

Measured CPU viewport refresh p95 at 78% zoom:
- Daily Tasks, 129 nodes, Sumi: 0.844 → 0.455 ms (46% lower).
- 10,000-node synthetic map, Sumi: 33.281 → 1.534 ms (95% lower, about 22× faster).
- Synthetic viewport visibility, label raster counts, and maximum artistic vertex count were unchanged.

Full QML diagnostic-shell frame recording, 601 samples:
- Median: 8.34 → 8.32 ms; p95: 11.32 → 12.00 ms; p99: 21.05 → 14.26 ms.
- Worst frame: 55.58 → 27.15 ms; frames over 25ms: 5 → 1; over 33ms: 3 → 0.
- Scene-build p95 did not improve (1.96 → 2.85 ms). These single recordings include compositor variability and blank viewport regions; they are not input-latency measurements or proof of consistently smooth 120FPS. Occasional stalls remain.

Validation:
- Final `python3 scripts/dev.py build`: passed, Release, existing build-macos tree.
- Final `python3 scripts/dev.py check`: all 18 fast/offscreen suites passed.
- Targeted offscreen split-sentence control test: passed (3 including setup/cleanup).
- `git diff --check`: passed.
- Existing UpdateDialog palette-binding and Sans Serif alias warnings remain outside this change.
- No native-window suites or installer/deployment/signing steps.

Session and scope:
- Backed up recovery/registry files locally before requesting normal quit. AppleScript returned “User cancelled” even though the process exited; no forced termination was used.
- Opened the verified build-macos development bundle. Accessibility inspection confirmed Daily Tasks reopened, including its Edited state.
- Temporary benchmark changes in src/main.cpp were removed, preserving the pre-existing updater changes exactly. Other pre-existing modifications remain intact.
- The mindarchy-handoff skill's required ./bin CLI location is absent. Its CLI target must be installed there for handoff; no map summary was sent. The report is persisted here instead.
