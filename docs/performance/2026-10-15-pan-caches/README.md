# Recovery and retained rendering caches — 2026-10-15

## What changed

Camera-only recovery snapshots now wait for a 300ms pause in camera movement. The fixed one-second checkpoint still saves document changes and in-progress text, notes, and date drafts during movement. Quit explicitly saves the latest viewport. Recovery remains atomic, in the existing file format. A crash during continuous panning can restore the earlier camera position; content/draft recovery cadence is unchanged.

Artistic connectors and underline trunks have stable geometry keys. Their CPU stroke paths survive culling, and the render thread retains their tessellated QSG geometry nodes. Unchanged meshes are reattached without re-tessellation or marking vertex data dirty. Text texture nodes likewise survive culling and are reused when the same raster returns. Raster keys invalidate changed text, style, images, zoom buckets, editing, and focus variants through the existing label pipeline. Geometry keys include position, style, background, thickness, reach, and detail; focus dimming uses a separate mesh variant.

Painter order is preserved by interleaving retained artistic meshes with dynamic shapes and overlays. Unchanged scene children remain in place. The scene cache owns both attached and detached nodes and destroys them on the render thread during eviction or scene teardown.

## Memory limits

- CPU connector paths: 2 MiB / 1,024 entries; trunks: another 2 MiB / 1,024 entries.
- Rendered meshes: 32 MiB / 2,048 entries.
- Text textures: 64 MiB / 1,200 entries, in addition to the existing 64 MiB CPU label cache.
- Eviction removes least-recently-used inactive paths and render nodes. Geometry required for the current frame may exceed the CPU path or mesh budgets; in that case no inactive geometry is retained. Keeping active CPU paths also preserves their mesh keys in dense, zoomed-out views. Byte counts estimate vertex/pixel payload, not driver allocation overhead or transient uploads.

The Daily Tasks run retained about 2.95 MiB of mesh data and 6.91 MiB of text textures. Detached resources are covered by ownership/teardown tests, including exactly-once texture destruction.

## Recovery profiling

A standalone probe invokes the actual `DocumentRecovery::checkpoint()` path against a temporary recovery file, with a stub providing unchanged draft state and the real engine/canvas supplying document and camera state. Each of 50 calls follows a pan. This measures checkpoint CPU/filesystem time, not whole UI frames or the one-second timer's cadence.

| Map | Before p95 | After p95 during motion | Snapshot rewrites before → after |
|---|---:|---:|---:|
| Daily Tasks saved copy, 129 nodes | 2.836 ms | 0.015 ms | 50 → 0 |
| Generated 10,000 nodes | 117.647 ms | 0.057 ms | 50 → 0 |

The after numbers measure skipping a camera-only snapshot, not making document serialization faster. Full saves still occur on content/draft changes, after motion settles, and on quit. Actual QML tests verify delayed view persistence and immediate draft/quit persistence.

## Full-frame comparison

Release arm64 build, Qt 6.11.2, macOS Metal, DPR 2, 1380×900 window. The diagnostic QML shell uses the same `DocumentRecovery` controller as the native document window, with its real one-second timer and QML draft provider. Recovery files and the map copy are temporary; the user's active map is not used for automated panning. This is not a native multiwindow integration test or physical trackpad latency measurement.

Each run uses 78% zoom, starts at the top of the map, pans ±24 logical pixels per frame, reverses every 120 frames, discards 10 warmup frames, and records 601 intervals. All six comparison runs had zero blank frames. No screenshots, profiler sampling, builds, or test suites ran concurrently with these measurements. A separate screenshot capture was inspected visually but its frame data was discarded because capture caused a stall. The initial `frames-baseline.json` uses an older sweep with empty regions and is exploratory only.

| Metric | Daily Tasks before, runs 1 / 2 | Daily Tasks after, runs 1 / 2 |
|---|---:|---:|
| Scene-build p95 | 3.417 / 1.593 ms | 0.664 / 0.664 ms |
| Branch stroke tessellations | 26,662 / 24,567 | 887 / 887 |
| Texture creations | 218 / 209 | 54 / 54 |
| Frame p99 | 17.457 / 11.704 ms | 16.828 / 13.319 ms |
| Worst frame | 24.625 / 20.944 ms | 26.449 / 23.637 ms |
| Frames above 33 ms | 0 / 0 | 0 / 0 |

| Metric | 10,000-node before | 10,000-node after |
|---|---:|---:|
| Scene-build p95 | 0.535 ms | 0.040 ms |
| Branch stroke tessellations | 5,885 | 130 |
| Texture creations | 22 | 5 |
| Frame p99 | 14.030 ms | 11.223 ms |
| Worst frame | 139.727 ms | 24.365 ms |
| Frames above 25 ms / 33 ms | 5 / 5 | 0 / 0 |

The large-map baseline's five large stalls are consistent with periodic expensive recovery saves. Deferring camera-only saves removes those stalls in this workload. Retained geometry and textures substantially reduce renderer work, but Daily Tasks' total frame timing did not consistently improve across these short runs. Compositor scheduling, CPU frequency, and first-use uploads still vary. This is evidence for reduced application work and eliminated periodic large-map stalls in the measured run, not a guarantee of universally hitch-free 120FPS.

## Validation

- `python3 scripts/dev.py build`: final development Release build passed.
- `python3 scripts/dev.py check`: all 18 fast/offscreen suites passed.
- Targeted offscreen recovery tests: camera deferral/idle persistence, typing/notes/date/quit, and failure preserving an editable window all passed.
- Cache tests cover reuse after culling, painter order, LRU eviction, retaining active entries, exactly-once texture release, scene teardown, and style/detail invalidation.
- Focused review found that CPU eviction could replace active geometry keys above 1,024 visible branches. A 1,400-node regression reproduced 375 unnecessary key replacements on an unchanged refresh; active paths are now exempt from eviction.
- The new recovery test failed against the original implementation, then passed after camera-only deferral. An initial cache test incorrectly assumed the fixture node was underlined; the fixture now explicitly selects that shape.
- Existing unrelated UpdateDialog palette-binding and Sans Serif alias warnings remain.
- No native-window test suites or release packaging were run.

## Reproduction

From the project root, after the normal build/check commands:

```sh
QT_QPA_PLATFORM=offscreen python3 docs/performance/2026-10-15-pan-caches/run_probe.py /path/to/a/copy.omm
QT_QPA_PLATFORM=offscreen python3 docs/performance/2026-10-15-pan-caches/run_probe.py fixture:10000
```

The runner uses the existing macOS CMake Makefiles build's compiler/link flags. It builds into a temporary directory and does not modify the input map. `frame-probe.patch` records temporary additions to `--render-benchmark`, including recovery setup, the top-of-map sweep, cache counters, and clean diagnostic exit. It is absent from the production entry point. Apply it only in a diagnostic checkout with compatible main.cpp, build, and run:

```sh
MINDARCHY_PROBE_RECOVERY=/tmp/pan-probe.recovery build-macos/mindarchy.app/Contents/MacOS/mindarchy --document /path/to/a/copy.omm --render-benchmark --share-server https://pan-probe.invalid --quit-after 30000
```

For the large fixture replace `--document ...` with `--nodes 10000`. Remove the patch and rebuild afterward. Do not combine frame timing with screenshot capture.

Implementation follows Qt's [scene graph node ownership and ordering](https://doc.qt.io/qt-6/qsgnode.html) and [texture-node ownership](https://doc.qt.io/qt-6/qsgsimpletexturenode.html) contracts. Measurements are local results, not claims from those references.

## Remaining limits

Full content/draft snapshots are still synchronous. First-visit rasterization/texture upload is still synchronous, and ordinary node-body geometry remains dynamic. If long stalls remain in interactive use, correlate those events with native input/frame traces before adding asynchronous snapshot serialization or a budgeted label preparation queue. Moving saves off-thread must preserve failure reporting, atomic replacement, revision ordering, and quit-time durability.
