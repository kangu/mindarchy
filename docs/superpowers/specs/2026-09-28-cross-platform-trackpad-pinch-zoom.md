# Cross-platform trackpad pinch-to-zoom — design

Date: 2026-09-28
Status: Implemented; conversational design and implementation plan approved
Scope: `MindCanvas` input handling, a Windows Precision Touchpad adapter, CMake platform wiring, and canvas/input tests.

## Goal

Make two-finger trackpad pinch smoothly zoom the mind map on macOS, Omarchy/Wayland, and the supported Windows 11 x64 platform, while preserving the point beneath the gesture and keeping existing pan, mouse-wheel, and Ctrl+wheel behavior.

## Current behavior

`MindCanvas::zoomAt()` already preserves the world-space point below its input screen coordinate and clamps zoom to the current range (`0.00001`–`4.0`). `wheelEvent()` treats trackpad-like wheel events without Control as pan and Control+wheel as zoom. It does not currently handle `QNativeGestureEvent::ZoomNativeGesture` or Windows Precision Touchpad pointer frames as pinch input.

Qt documents `ZoomNativeGesture` for two-finger pinch on macOS and Wayland. Wayland delivery depends on the compositor supporting the pointer gestures protocol. Qt's documented native-gesture table does not list Windows. The Windows release target is Windows 11 x64, where the Precision Touchpad APIs can expose two-finger WM_POINTER input after the app registers a window as touchpad-capable.

## Design

### Shared canvas manipulation

All platform adapters send normalized manipulation updates to one `MindCanvas` path. The normalized update contains a canvas-local focal point, an incremental zoom factor, and an optional pan translation. For an update, the canvas keeps the same world point under the focal point, applies any simultaneous pan translation, clamps zoom to the existing limits, and refreshes the view once. A positive zoom delta zooms in; a negative delta zooms out.

The application adds no easing delay to direct manipulation. It applies the platform's incremental gesture updates as they arrive so the canvas tracks the fingers. Native event coalescing and Windows Interaction Context output are consumed as platform-provided; the app does not replay the same gesture through both a native stream and a synthesized wheel stream.

### macOS and Omarchy/Wayland

Handle Qt `QNativeGestureEvent` zoom updates at the Qt Quick window/canvas boundary. Convert Qt's documented incremental zoom value to a positive scale factor (`1 + value`) and map the event focal point into `MindCanvas` coordinates. Handle gesture begin/end only as lifecycle markers; ignore unrelated rotate and smart-zoom gestures.

On Wayland, native pinch works when the compositor forwards pointer-gesture pinch updates to Qt. If the compositor does not provide them, existing pan and Ctrl+wheel zoom remain available; the app must not reinterpret ordinary two-finger scroll as pinch.

### Windows 11 Precision Touchpad

Use a Windows-only adapter for the app's top-level Qt window. Register that window with `RegisterTouchpadCapableWindow` and feed its touchpad `WM_POINTER` frames to the Windows Interaction Context APIs. Convert system-recognized zoom and pan manipulations to the shared canvas update, using the pointer's stable screen location as the focal point mapped into canvas coordinates.

Registration and native message handling are enabled only when the required Windows APIs are available and initialization succeeds. The adapter processes the full touchpad manipulation stream, including pan, and does not forward a processed frame for duplicate wheel handling. If registration or recognizer setup fails, leave the window unregistered and preserve normal Qt wheel handling and Ctrl+wheel zoom. The application respects Windows touchpad settings through the Interaction Context path.

### Existing input behavior

- Two-finger scrolling continues to pan the map.
- Ctrl+mouse-wheel and Ctrl+wheel zoom remain available on all platforms.
- Mouse wheel zoom continues to use the wheel event position as its focal point.
- Pinch interaction does not select nodes, begin branch drags, or change node placement.
- Image resizing retains priority when its handle is active, matching current input handling.

## Error and lifecycle handling

- Begin, update, end, and cancellation reset per-gesture state so a later gesture starts from fresh coordinates.
- Ignore non-finite or non-positive normalized scale factors; zoom remains within current bounds.
- On Windows, unregister the window when the adapter or native window is torn down. If native setup fails, preserve the existing wheel path rather than partially consuming touchpad input.
- Native zoom and pan updates are handled once. A Windows pointer gesture handled by the adapter is not also applied from its synthesized wheel equivalent.

## Verification

Automated canvas tests synthesize native zoom updates and verify zoom direction, focal-point stability, bounds, invalid-input handling, combined pan/zoom, and canvas-local focal coordinates. Existing wheel tests continue to verify that trackpad scroll pans and Ctrl+wheel zooms. The Windows adapter includes fake-API tests for pointer-frame normalization, cancellation, teardown, and registration-failure pass-through; these tests still need to run in a Windows 11 Qt build.

Platform acceptance requires a physical-device smoke check before claiming full platform support:

- macOS: native two-finger pinch in/out, anchored under the pointer, with existing scrolling unchanged.
- Omarchy/Wayland: the same checks on the supported compositor/protocol path; record the compositor and Qt platform plugin used.
- Windows 11 x64 with a Precision Touchpad: pinch in/out and two-finger pan, checking settings-respecting behavior and no duplicate wheel movement. Also verify Ctrl+wheel fallback.

The macOS arm64 `mindarchy` and `canvas_test` targets build, and the offscreen canvas suite passes (42 tests). The wider `ctest -LE '^native$'` run still fails in the UI suite: `desktopMenusExposeSharedCommands` expects a menu count of 1 but receives 3, and `codingSessionIndicatorsTrackRuntimeLifecycle` crashes while querying a QML visual. Windows adapter tests and build remain unverified because this macOS workspace has no Windows compiler or SDK. Physical trackpad checks on macOS, supported Omarchy/Wayland, and Windows 11 Precision Touchpad remain outstanding; the current environment cannot establish Omarchy or Windows hardware behavior.

## Acceptance criteria

1. Pinch zoom on each supported input path follows the user's gesture continuously, in the correct direction, without a delayed easing tail.
2. The map point under the gesture focal point remains stationary except for intentional simultaneous pan translation.
3. Zoom clamps to the existing range and invalid or cancelled input leaves the canvas in a valid state.
4. Two-finger scroll remains pan; Ctrl+wheel remains zoom; no handled gesture is applied twice.
5. macOS, supported Omarchy/Wayland, and Windows 11 Precision Touchpad physical checks pass before the behavior is described as validated on all three platforms.

## Platform references

- Qt 6 `QNativeGestureEvent`: https://doc.qt.io/qt-6/qnativegestureevent.html
- Qt 6.2 Wayland native pinch support: https://doc.qt.io/qt-6/whatsnew62.html
- Microsoft Precision Touchpad overview: https://learn.microsoft.com/en-us/windows/win32/input-precisiontouchpad/precision-touchpad-portal
- Microsoft `RegisterTouchpadCapableWindow` guidance: https://learn.microsoft.com/en-us/windows/win32/input-precisiontouchpad/registertouchpadcapable
- Microsoft touchpad pointer frame information: https://learn.microsoft.com/en-us/windows/win32/input-precisiontouchpad/getpointertouchpadinfo
