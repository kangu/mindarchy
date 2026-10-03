# Cross-platform Trackpad Pinch-to-Zoom Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add direct, focal-point-preserving trackpad pinch zoom to macOS, supported Omarchy/Wayland, and Windows 11 Precision Touchpads while preserving existing pan and wheel controls.

**Architecture:** Route platform gesture input into one `MindCanvas` manipulation method that applies incremental scale and optional pan in a single refresh. Receive macOS/Wayland gestures from Qt native gesture events; on Windows, use a window-scoped Precision Touchpad adapter backed by Windows Interaction Context APIs, with ordinary Qt wheel handling retained when setup fails.

**Tech Stack:** C++17, Qt 6 Quick/Gui/Test, Windows Pointer Input and Interaction Context APIs, CMake.

**Spec:** `docs/superpowers/specs/2026-09-28-cross-platform-trackpad-pinch-zoom.md`

## Global Constraints

- Preserve current zoom bounds: `0.00001` through `4.0`.
- Keep the world point under the gesture focal point stationary except for intentional simultaneous pan.
- Keep two-finger wheel scrolling as pan and Ctrl+wheel as zoom.
- Apply direct gesture updates immediately; do not add delayed easing.
- Never apply one physical gesture through both the native manipulation path and a synthesized wheel path.
- Windows native touchpad handling must respect system settings and cleanly fall back when registration or recognizer initialization fails.
- Physical support claims require smoke checks on macOS, the supported Wayland compositor, and Windows 11 Precision Touchpad hardware.

## Review Focus

1. A gesture focal point over an offset canvas (for example, with a sidebar open) must map to canvas-local coordinates; test native-event coordinate conversion with a nonzero canvas scene origin.
2. A zoom factor at or below zero, NaN, or infinity must not corrupt pan/zoom state; test invalid normalized updates.
3. A gesture cancellation followed by a new gesture must not reuse stale pointer or scale state; test begin/update/cancel/begin/update on the Windows adapter.
4. A Windows adapter that fails registration must leave Qt wheel events available; test initialization failure and pass-through.
5. Simultaneous Windows pan and zoom must preserve the focal point after pan translation and refresh once per normalized update; test a combined update.

---

### Task 1: Normalize canvas manipulation and support Qt native zoom gestures

**Files:**
- Modify: `src/canvas.h`
- Modify: `src/canvas.cpp`
- Test: `tests/canvas_test.cpp`

**Interfaces:**
- Produces `MindCanvas::applyGestureUpdate(QPointF focal, qreal zoomFactor, QPointF panDelta = {})`, which applies one incremental platform update.
- Produces a `QQuickWindow` event-filter attachment that observes `QNativeGestureEvent::ZoomNativeGesture` for the canvas's current window and maps its position through `mapFromScene()` into canvas coordinates.
- Consumes existing `zoomAt()`, `mapToWorld()`, `mapFromWorld()`, and `wheelEvent()` behavior.

- [x] **Step 1: Add failing canvas tests** named `nativePinchZoomAnchorsAtFocalPoint`, `nativePinchZoomClampsToExistingBounds`, `gestureUpdateAppliesPanAndZoomTogether`, `gestureUpdateIgnoresInvalidScale`, and `nativeGestureUsesCanvasLocalFocalPoint`. Assert zoom direction and bounds, invariant world point, translated focal result for combined pan/zoom, unchanged state for invalid scale, and correct local conversion when the canvas has a nonzero scene origin.
- [x] **Step 2: Run the focused tests and verify they fail** because normalized updates and native gesture handling are not implemented.

  Run from `qt-prototype`: `cmake --build build-release-macos/arm64 --target canvas_test --parallel 4 && QT_QPA_PLATFORM=offscreen ./build-release-macos/arm64/canvas_test nativePinchZoomAnchorsAtFocalPoint nativePinchZoomClampsToExistingBounds gestureUpdateAppliesPanAndZoomTogether gestureUpdateIgnoresInvalidScale nativeGestureUsesCanvasLocalFocalPoint`

  Expected: compilation or test failure for the new cases; existing tests remain unchanged.
- [x] **Step 3: Implement the normalized update and native event filter** in `MindCanvas`. For a valid factor, capture `mapToWorld(focal)`, apply pan delta to `m_pan`, clamp the multiplied zoom to existing limits, then set pan so the captured world point remains beneath `focal + panDelta`; call `refresh()` once. Install/reinstall the filter when `windowChanged` changes, remove it when the window changes or the canvas is destroyed, accept only `ZoomNativeGesture`, and convert Qt's incremental value with `1 + value`.
- [x] **Step 4: Run the five focused tests and the full canvas test**.

  Run: `QT_QPA_PLATFORM=offscreen ./build-release-macos/arm64/canvas_test`

  Expected: PASS, including existing wheel-pan and Ctrl+wheel tests.
- [ ] **Step 5: Commit the Qt gesture path** with message `feat: handle native trackpad pinch zoom`.

### Task 2: Add the Windows 11 Precision Touchpad adapter

**Files:**
- Create: `src/windowstouchpadinput.h`
- Create: `src/windowstouchpadinput.cpp`
- Modify: `CMakeLists.txt`
- Modify: `src/canvas.h`
- Modify: `src/canvas.cpp`
- Test: `tests/windowstouchpadinput_test.cpp`

**Interfaces:**
- Produces Windows-only `WindowsTouchpadInput`, scoped to a `QQuickWindow`, with `bool attach(QQuickWindow *, UpdateCallback)`, `void detach()`, and a callback carrying `{QPointF focal, qreal zoomFactor, QPointF panDelta}`. Implement it as a `QAbstractNativeEventFilter` registered with `QCoreApplication`; match messages to the window HWND and return handled only for successfully processed touchpad pointer frames.
- Consumes the normalized update contract from Task 1; the canvas maps window screen coordinates to its local coordinates and forwards one update.
- CMake includes the adapter only under `WIN32`; non-Windows builds remain independent of Windows headers and libraries.

- [ ] **Step 1: Add failing adapter tests** for `registerFailurePassesThroughMessages`, `recognizedPanAndZoomEmitOneCombinedUpdate`, `cancelResetsPointerHistory`, and `windowTeardownUnregistersTouchpadInput`. Use an injectable native API seam so tests do not require touchpad hardware; assert registration failure does not consume the message, recognized output emits one normalized update, cancellation clears state, and teardown unregisters.
- [ ] **Step 2: Run the Windows-targeted tests to verify they fail** before adapter implementation.

  Run in a Windows 11 Qt build: `cmake --build build --target windowstouchpadinput_test --parallel 4 && ctest --test-dir build -R '^windowstouchpadinput$' --output-on-failure`

  Expected: the adapter test target is absent or the new test cases fail.
- [ ] **Step 3: Implement window registration and Interaction Context translation** in `WindowsTouchpadInput`. Register with `RegisterTouchpadCapableWindow`, process touchpad `WM_POINTER` frame history through Windows Interaction Context, translate recognized zoom and pan output into incremental factors, pan deltas, and a stable screen focal point, and unregister on teardown. If API initialization fails, do not consume messages. Do not forward a successfully processed pointer frame into duplicate Qt wheel handling.
- [ ] **Step 4: Integrate the adapter with the canvas window lifecycle**. Create it for the current `QQuickWindow` only on Windows; convert focal screen coordinates to window scene coordinates and then canvas-local coordinates before calling `applyGestureUpdate()`. Destroy/recreate it on window changes, and preserve standard Qt wheel behavior if initialization fails.
- [ ] **Step 5: Run adapter tests and compile the Windows application target**.

  Run: `cmake --build build --target windowstouchpadinput_test mindarchy --parallel 4 && ctest --test-dir build -R '^windowstouchpadinput$' --output-on-failure`

  Expected: PASS; Windows app compiles with the adapter and non-Windows CMake builds do not compile Windows-only sources.
- [ ] **Step 6: Commit the Windows adapter** with message `feat: add Windows precision touchpad gestures`.

### Task 3: Cross-platform regression checks and release acceptance

**Files:**
- Modify: `tests/canvas_test.cpp` (only if integration reveals a missing regression case)
- Modify: `tests/windowstouchpadinput_test.cpp` (only if integration reveals a missing regression case)
- Modify: `docs/superpowers/specs/2026-09-28-cross-platform-trackpad-pinch-zoom.md` (record verified platforms and limitations)

**Interfaces:**
- Consumes the shared `MindCanvas::applyGestureUpdate()` path and the Windows adapter callback from Tasks 1–2.
- Produces recorded validation results; does not change public input semantics.

- [ ] **Step 1: Run focused canvas and Windows adapter tests** (macOS canvas tests pass; Windows adapter tests need a Windows SDK/build) in the appropriate platform build environments and confirm two-finger pan plus Ctrl+wheel regression cases still pass.
- [ ] **Step 2: Run the macOS physical-device smoke check**: pinch in/out tracks continuously, stays anchored beneath the gesture, and two-finger scrolling still pans.
- [ ] **Step 3: Run the supported Omarchy/Wayland smoke check**: record compositor and Qt platform plugin, confirm native pinch anchoring when the compositor supports pointer gestures, and confirm two-finger scroll remains pan when it does not.
- [ ] **Step 4: Run the Windows 11 Precision Touchpad smoke check**: verify pinch and pan, OS gesture settings are respected, no duplicated movement occurs, and Ctrl+wheel fallback works.
- [ ] **Step 5: Record platform results in the spec**. Mark each physical platform as verified only when that device check passed; explicitly leave unavailable platform checks pending.
- [ ] **Step 6: Commit verification notes** with message `docs: record trackpad zoom platform validation`.
