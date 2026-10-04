# Development and release pipeline

## Findings and measured baseline

The September 22 macOS release run spent 123.45 seconds in the non-native CTest tier and 35.09 seconds in native Cocoa tests. The offscreen UI executable alone took 97.86 seconds across 70 test cases. Its per-case reset waits and animation-oriented checks make it useful as an extended regression suite, but unsuitable as the routine UI gate.

The UI suite has a 350 ms reset wait before each case, plus 81 explicit wait calls in its source and timed drag events. Some waits validate actual animations. Removing them indiscriminately would create timing-dependent failures.

Other avoidable work was present:

- Default CMake builds included every test executable, including repeated compilation of application resources and platform sources.
- `test.sh` and `live-tests.sh` used separate qmake directories, duplicated shared compilation, and diverged from the current CMake suite inventory.
- macOS installer builds use a separate release tree and perform deployment, signing and packaging. They are unsuitable for routine edit/build cycles.
- Re-running CMake configuration for every command adds Qt discovery overhead. Generated builds already detect when configuration inputs change.

## Development commands

```sh
python3 scripts/dev.py build
python3 scripts/dev.py check
python3 scripts/dev.py native
```

`build` builds the app and its required dependencies only. `check` builds and runs the fast offscreen suites, in parallel. `ui` runs a focused critical UI workflow (canvas keyboard creation, editing, folding, and document round-trip); `ui-extended` runs the complete UI regression suite. `native` runs the opt-in native window-management suites (opens real windows). All reuse the existing CMake build tree. The smoke UI and check commands do not open native windows.

Measured warm runs on this Mac after the changes:

| Operation | Wall time |
| --- | ---: |
| App build, no source changes | 3.1 s |
| Build fast test targets and run checks | 5.3 s |
| Fast tests alone | 2.63 s |
| Earlier full CTest run | 132.86 s |
| Critical UI smoke (CTest) | 1.31 s |
| `dev.py ui` warm run | 5.4 s |
| Default release test selection (13 tests) | 12.36 s |

These are warm measurements, not clean compilation estimates. Header edits still rebuild their dependents. The first configuration/build costs more.

Use `--qt /path/to/Qt` on initial setup, `--build-dir path` to choose a tree, and `--jobs N` to cap compilation concurrency (default: up to 8). macOS defaults to `build-macos`; other hosts use `build`. Windows multi-configuration builds use Release. `scripts/test.sh` delegates to the fast checks.

## When to run broader tests

- Documentation or script changes: syntax/configuration checks; no app restart.
- Engine, layout, rendering or serialization changes: fast checks.
- A specific QML interaction change: build `ui_test` and run the relevant QtTest function with `QT_QPA_PLATFORM=offscreen`. Example on macOS: `QT_QPA_PLATFORM=offscreen build-macos/ui_test pastedFontSizesFollowNodeDepth`.
- Focused QML interaction changes: `python3 scripts/dev.py ui` (offscreen, under 10 seconds warm).
- Broad QML regression coverage: `python3 scripts/dev.py ui-extended`; it retains the full UI cases and their animation waits.
- Release validation or requested native-window diagnosis: `python3 scripts/dev.py full` (fast+offscreen, no flicker); `python3 scripts/dev.py native` for the window-management suites (opens real windows).
- Requested visual replay only: `python3 scripts/dev.py live` or `scripts/live-tests.sh`.

Do not run the full suite after every edit. Native tests have a shared CTest desktop lock so they cannot race each other if someone enables parallel execution. They still need a real desktop to exercise OS behavior.

## CMake and release behavior

Tests are excluded from the default build. Explicit targets are `mindarchy-tests-fast` and `mindarchy-tests`. `BUILD_TESTING=OFF` disables test configuration and the Qt Test requirement altogether.

For direct CMake usage:

```sh
cmake --build build --target mindarchy-tests-fast --parallel
ctest --test-dir build -L '^fast$' --parallel 4 --output-on-failure

# Full release validation; build all test binaries first.
cmake --build build --target mindarchy mindarchy-tests --parallel
ctest --test-dir build -LE '^native$' --output-on-failure
ctest --test-dir build -L '^native$' --output-on-failure
```

The macOS and Windows release scripts run fast offscreen tests and the critical UI smoke check by default, excluding the extended UI and native desktop suites. Pass `--full-tests` on macOS or `-FullTests` on Windows to build and run all offscreen suites, including extended UI. Native window tests are excluded from both release profiles and from the `mindarchy-tests` build target; use `dev.py native` explicitly when needed. Omarchy's makepkg/qmake packaging path does not currently run CTest: run `dev.py full` on the Linux release host as a separate release gate. GitHub publishing uploads existing artifacts and does not certify their tests.

Separate platform/architecture release trees remain appropriate. Installer staging and clean makepkg builds favor reproducible packages rather than incremental development speed.

## Further improvements worth measuring

1. Replace individual UI waits with observable completion conditions, preserving explicit animation tests. Measure per-case runtime before changing timing behavior.
2. Evaluate Ninja for a fresh build directory; the current Makefiles tree is retained to avoid a forced rebuild. Ninja and a compiler cache were not available on this Mac during this audit.
3. Consider compiler caching for clean builds and CI, after measuring actual compilation costs. It will not accelerate deliberate UI waits.
4. Add hosted per-platform release checks, particularly a formal Linux gate. Keep native window tests as an explicit diagnostic command. No CI workflows were present in this repository during the audit.
