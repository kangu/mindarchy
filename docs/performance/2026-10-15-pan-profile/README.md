# Pan rendering investigation — 2026-10-15

## Workload and measurement

The saved Daily Tasks map contains 129 nodes and uses Sumi branch styling. Tests used a temporary copy, without changing the source map. A generated 10,000-node map exercises scaling. Builds are Release, Qt 6.11.2, arm64 macOS.

`probe.cpp` exercises the production canvas with a 1512×900 logical viewport, DPR 1, zooms 30%, 78%, and 120%. Layout animation is stopped before measurement. It pans vertically in 24px steps from the top of the map, then reverses. Runs are capped at 600 events. Only refresh events that cross the existing 100px culling margin contribute to refresh percentiles. The separate branch tessellation measurement excludes GPU upload, QML bindings, compositor work, and input latency. Baseline Daily Tasks at 120% used 760 events before the cap was added; compare the 78% results for matching workloads.

The frame probe uses the complete QML diagnostic shell on Metal, DPR 2, a 1380×900 window, 78% zoom, 10 warmup frames, and 601 measured frame intervals. It pans ±24px vertically with direction changes every 120 frames. This path includes blank areas. `visible_rendered` describes only the last frame. This is not a measurement of user-input latency, and the diagnostic shell does not exercise all native multiwindow/recovery behavior. A macOS `sample` CPU capture ran alongside the frame probes. No QML Profiler trace was collected.

## Findings and changes

- Crossing the culling margin previously resolved styles for every node and walked the document tree to recalculate branch reach. The canvas now caches styles and reach on document changes, including theme, structural, and undo changes.
- `displayRect()` evaluated a full-node fallback copy even when its target rectangle existed. It now reads the target directly and only looks up the fallback on a miss.
- Artistic-style classification built a string list inside the node loop. It is now evaluated once per refresh. Node iteration also avoids copying whole nodes.
- The split-sentence QML control included `selectedSentenceCount` in a camera-dependent binding. The baseline CPU sample shows `viewChanged` → binding evaluation → `selectedSentenceCount` → rich-text parsing. A separate selection-dependent property now keeps that parsing out of camera updates.
- Geometry rebuilds still tessellate all visible artistic branches and upload newly exposed label textures. Those costs have not been removed.

## CPU results at 78% zoom

| Workload | Baseline refresh p95 | Final refresh p95 | Improvement |
|---|---:|---:|---:|
| Daily Tasks, 129 nodes, Sumi | 0.844 ms | 0.455 ms | 46% lower |
| Synthetic 10,000 nodes, Sumi | 33.281 ms | 1.534 ms | 95% lower (~22×) |
| Synthetic 10,000 nodes, Rounded | 20.472 ms | 0.942 ms | 95% lower |

The 10,000-node Sumi workload had at most 28 visible nodes, 120 viewport refreshes, and 168 newly rasterized labels in both runs. The maximum artistic vertex count remained 85,824. This measures CPU preparation, not end-to-end FPS. A 120Hz frame has 8.33ms for all work; 60Hz has 16.67ms.

`after.json` and `scaling-after.json` capture the intermediate cache changes before moving artistic-style classification out of the loop. `final.json` and `scaling-final.json` include all changes.

## Full-frame results on Daily Tasks

| Metric (601 intervals) | Baseline | Final |
|---|---:|---:|
| Frame median | 8.34 ms | 8.32 ms |
| Frame p95 | 11.32 ms | 12.00 ms |
| Frame p99 | 21.05 ms | 14.26 ms |
| Worst frame | 55.58 ms | 27.15 ms |
| Frames above 25 ms | 5 | 1 |
| Frames above 33 ms | 3 | 0 |
| Pan preparation p95 | 1.35 ms | 1.04 ms |
| Scene build p95 | 1.96 ms | 2.85 ms |

These are individual recordings, not repeated statistical trials. Tail stalls decreased in this recording, while p95 frame and scene-build timing did not improve. Compositor scheduling, texture uploads, profiling overhead, and cache state contribute variability. The CPU results establish a large-map preparation improvement; they do not prove uniformly smooth 120FPS or explain every hitch in the native app. Remaining stalls need native-input profiling.

## Further work, in priority order

1. Profile real trackpad input in the native document shell, including the one-second recovery checkpoint. Recovery compares viewport state and can serialize/write a full snapshot during continuous panning. This is a plausible remaining periodic source, not a measured cause in the diagnostic-shell run. Preserve draft and crash recovery guarantees if separating view persistence from document snapshots.
2. Retain branch meshes and GPU textures in bounded, spatially partitioned chunks. Pan by transform and upload only entering/dirty chunks; avoid rebuilding one combined geometry buffer on each culling refresh. Use an explicit memory budget and eviction policy.
3. Prepare labels ahead of motion in a bounded queue and limit texture uploads per frame. Confirm text sharpness at Retina scale and zoom bucket transitions before considering the work complete.
4. Introduce a spatial index for nodes AND connector bounds if larger maps still spend too much time scanning offscreen nodes. Include crossing edges, manual layouts, animations, focus mode, folding, and edits in validation.

Qt's [scene graph renderer guidance](https://doc.qt.io/qt-6/qtquick-visualcanvas-scenegraph-renderer.html) emphasizes retained GPU geometry and batching. Its [performance guidance](https://doc.qt.io/qt-6/qtquick-performance.html) also supports avoiding repeated binding evaluation. These are architectural references; the numbers above come from this repository's probes.

## Reproducing the CPU probe

From the repository root, using the existing macOS CMake Makefiles build:

```sh
python3 scripts/dev.py build
python3 scripts/dev.py check
QT_QPA_PLATFORM=offscreen python3 docs/performance/2026-10-15-pan-profile/run_probe.py fixture:10000
QT_QPA_PLATFORM=offscreen python3 docs/performance/2026-10-15-pan-profile/run_probe.py /path/to/map.omm
```

The runner compiles a standalone probe against the existing canvas test flags and libraries in a temporary directory. It does not modify CMake targets or save the map. `frame-probe.patch` records the temporary changes to the existing `--render-benchmark` mode; these changes are intentionally absent from the production app. To reproduce full frame measurements, apply that patch in a clean diagnostic checkout, build, then run the app with `--document /path/to/a/copy.omm --render-benchmark --share-server https://pan-probe.invalid --quit-after 30000`. Remove the patch and rebuild afterwards. Do not apply it over unrelated benchmark edits.

## Validation

- Incremental Release build with `python3 scripts/dev.py build`.
- `python3 scripts/dev.py check`: 18 fast/offscreen suites.
- Targeted offscreen `selectedNodeSplitActionIsAvailableOnlyForMultipleSentences`: passed.
- New canvas regression covers styled nodes after culling refresh, undo, theme replacement, and branch growth matching a fresh renderer.
- Existing unrelated `UpdateDialog.qml:30` palette binding-loop and missing Sans Serif font-alias warnings were present in the targeted UI run; no test failure.
- No native-window test suites, release packaging, signing, or deployment were run.
