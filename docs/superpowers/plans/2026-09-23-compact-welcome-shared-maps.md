# Compact Welcome Screen and Shared Map History Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax.

**Goal:** Replace the six large Welcome thumbnails with a compact three-section dashboard for creating template maps, opening local files, and reopening recently used shared maps.

**Architecture:** Add two built-in editable map templates through the Engine. Extend the existing ShareCoordinator with a bounded, account/server-scoped list of successfully opened shared maps. Route shared-map reopen through the app's Welcome document workspace and the existing join/fetch path, then replace the home overlay with the loaded map only after its first remote state applies. Keep local recents and collaboration transport as they are.

**Tech Stack:** C++20, Qt 6 Core/Qml/Quick/Network/Test, Qt Quick Controls, QSettings, existing Engine, MacApplication/ShareCoordinator and CTest tiers.

**Spec:** `docs/superpowers/specs/2026-09-23-compact-welcome-shared-maps.md`

## Global Constraints

- Store shared-map history under a server-URL-plus-account-scoped identity.
- Persist at most 15 shared-map history entries, ordered by most recently opened.
- Record an entry only after the initial shared-map snapshot is successfully fetched and applied.
- Never write remote snapshots, collaboration logs, cookies, access tokens, or passwords to shared-history settings.
- Reopening a shared map must not attach it to or overwrite a different active document.
- Local maps continue to come from `Engine::recentMaps()` and retain their modification-date sort behavior.
- Preserve keyboard access, readable focus states, and accessible names for every action and map row.

## Review Focus

- A shared map disappears or access is revoked between displaying history and opening it: report the failure, retain the history row, and leave other documents untouched.
- An initial snapshot fails to parse/apply: do not record a successful-open entry or replace Welcome with an empty map.
- The account or server changes: never display one identity's shared history in another identity's section.
- A template ID is unknown or creation fails: keep the Welcome screen visible and provide a usable error.
- A narrow viewport or empty section removes keyboard focus targets: tab/arrows must skip disabled items without trapping focus.

---

## File map

- Modify `src/engine.h` and `src/engine.cpp` with `Engine::loadWelcomeTemplate(const QString &templateId)`; this creates ordinary editable node graphs for `client-planner` and `meeting-agenda`.
- Modify `src/collaboration/sharecoordinator.h/.cpp` to expose `recentSharedMaps`, record successful initial opens, scope persisted metadata by server and account, and emit a success signal only after the remote state applies.
- Modify `src/macapplication.h/.cpp` and the Welcome window bridge to open a shared map in the dedicated Welcome workspace and reveal it after load success; keep failure handling on that workspace.
- Modify `qml/Main.qml`, `qml/DocumentWorkspace.qml`, and `qml/WelcomeScreen.qml` to route template/shared actions and build the compact three-section layout.
- Modify `tests/engine_test.cpp`, `tests/sharecoordinator_test.cpp`, `tests/application_test.cpp`, and `tests/ui_test.cpp` with focused behavior coverage. Add only the smallest necessary test seam for account-scoped settings and a fake map-state response.
- Modify `CMakeLists.txt` only if a new focused test target is required; otherwise use existing test targets and fast labels.

### Task 1: Create real editable Welcome templates

**Files:**
- Modify: `src/engine.h`
- Modify: `src/engine.cpp`
- Test: `tests/engine_test.cpp`

**Interface:** `Q_INVOKABLE bool Engine::loadWelcomeTemplate(const QString &templateId)` accepts exactly `client-planner` and `meeting-agenda`. It replaces only the untouched blank Welcome document; returns `false` for an unsupported ID without modifying the graph. Successful calls create a regular editable map and emit the normal `changed` signal. Keep builder helpers private to Engine: `bool buildClientPlanner()` and `bool buildMeetingAgenda()`.

- [ ] **Step 1: Add failing tests for both template shapes and unsupported IDs.** Assert the root title, required section labels, reachability of all created nodes, and node count bounds. Capture `documentBytes()` before an unknown ID and assert it is unchanged afterward.

```cpp
Engine engine(nullptr, Engine::InitialContent::Blank);
QVERIFY(engine.loadWelcomeTemplate(QStringLiteral("client-planner")));
QCOMPARE(engine.nodes().value(1).text, QStringLiteral("Client planner"));
QVERIFY(engine.visibleIds().size() >= 8);
const QByteArray beforeUnknown = engine.documentBytes();
QVERIFY(!engine.loadWelcomeTemplate(QStringLiteral("unknown")));
QCOMPARE(engine.documentBytes(), beforeUnknown);
```
- [ ] **Step 2: Run `cmake --build build-release-macos/arm64 --target engine_test && ctest --test-dir build-release-macos/arm64 -R '^engine$' --output-on-failure`; confirm the new test fails because the method is absent.**
- [ ] **Step 3: Implement the two explicit graph builders.** `client-planner` contains a Client planner root with Client, Work hours, Meeting agendas, and Follow-ups branches; Meeting agendas contains Upcoming meetings, Agenda items, Decisions, and Follow-ups. `meeting-agenda` contains a Meeting agenda root with Purpose, Attendees, Agenda items, Decisions, and Action items. Use ordinary nodes and normal layout so users can edit, move, and save the result.

```cpp
bool Engine::loadWelcomeTemplate(const QString &templateId) {
    if (edited() || !documentPath().isEmpty() || visibleIds().size() != 1) return false;
    if (templateId == QStringLiteral("client-planner")) return buildClientPlanner();
    if (templateId == QStringLiteral("meeting-agenda")) return buildMeetingAgenda();
    return false;
}
```
- [ ] **Step 4: Rebuild and run `engine_test`; verify both template graphs and the unchanged-on-error assertion pass.**

### Task 2: Persist account-scoped recently opened shared maps

**Files:**
- Modify: `src/collaboration/sharecoordinator.h`
- Modify: `src/collaboration/sharecoordinator.cpp`
- Test: `tests/sharecoordinator_test.cpp`

**Interface:** Add `Q_PROPERTY(QVariantList recentSharedMaps READ recentSharedMaps NOTIFY recentSharedMapsChanged)`. Persist entries with `serverUrl`, `accountName`, `mapId`, `name`, `owner`, `role`, and `lastOpenedUtc`. Add `recentSharedMapsChanged()` and a private record method called only after `handleMapStateReady()` has successfully applied the returned bytes to the Engine.

- [ ] **Step 1: Add tests that deliver an initial state for one map and assert one persisted entry with its title and a timestamp; redeliver the same map and assert it updates instead of duplicating.**

```cpp
coordinator.handleMapStateReadyForTest(mapId, validState, 1);
QCOMPARE(coordinator.recentSharedMaps().size(), 1);
QCOMPARE(coordinator.recentSharedMaps().first().toMap().value("mapId").toString(), mapId);
coordinator.handleMapStateReadyForTest(mapId, validState, 2);
QCOMPARE(coordinator.recentSharedMaps().size(), 1);
```
- [ ] **Step 2: Run `cmake --build build-release-macos/arm64 --target sharecoordinator_test && ctest --test-dir build-release-macos/arm64 -R '^sharecoordinator$' --output-on-failure`; confirm the history property/test is missing.**
- [ ] **Step 3: Use QSettings with the existing notification scope hash convention (normalized server URL plus account name). Load on sign-in/server identity changes; sort descending by `lastOpenedUtc`; trim to 15. Persist metadata only. If Engine rejects the remote bytes, emit failure and do not update history.

```cpp
QVariantList entries = settings.value(historyKeyFor(serverUrl(), accountName())).toList();
QVariantMap item{{"serverUrl", serverUrl()}, {"accountName", accountName()},
                 {"mapId", mapId}, {"name", name}, {"owner", owner},
                 {"role", role}, {"lastOpenedUtc", QDateTime::currentDateTimeUtc()}};
bool found = false;
for (auto it = entries.begin(); it != entries.end(); ++it) {
    if (it->toMap().value("mapId").toString() == mapId) { *it = item; found = true; break; }
}
if (!found) entries.append(item);
std::stable_sort(entries.begin(), entries.end(), [](const QVariant &a, const QVariant &b) {
    return a.toMap().value("lastOpenedUtc").toDateTime() >
           b.toMap().value("lastOpenedUtc").toDateTime();
});
while (entries.size() > 15) entries.removeLast();
settings.setValue(historyKeyFor(serverUrl(), accountName()), entries);
```
- [ ] **Step 4: Rebuild and run `sharecoordinator_test`; verify deduplication, ordering, 15-entry trimming, failure behavior, and server/account isolation.**

### Task 3: Reopen shared history into an isolated document workspace

**Files:**
- Modify: `src/macapplication.h`
- Modify: `src/macapplication.cpp`
- Modify: `src/collaboration/sharecoordinator.h/.cpp`
- Test: `tests/application_test.cpp`
- Test: `tests/sharecoordinator_test.cpp`

**Interface:** Add `Q_INVOKABLE void MacApplication::openSharedMap(const QString &serverUrl, const QString &mapId)` reachable through a `desktopApplication` context property. It uses the `MacDocumentWindow` ShareCoordinator associated with the dedicated Welcome window to choose the server, join the map, and fetch its snapshot. Add `ShareCoordinator::sharedMapOpened(QString mapId, QString title)` after the first state applies; on success `MacApplication` hides Welcome and focuses the loaded workspace. On failure keep Welcome visible, show the error there, and preserve all other document Engines.

- [ ] **Step 1: Add an application test that starts with an edited local document, opens Welcome in a separate workspace, requests a shared map through a fake ShareClient response, and asserts the original document and contents are unchanged while the second Engine receives the remote nodes.**
- [ ] **Step 2: Add a failure test for a rejected/invalid initial state; assert Welcome remains visible, no history item is recorded, and the existing active document remains intact. Run `application_test` and confirm the tests fail before implementation.**
- [ ] **Step 3: Wire the Welcome host request into MacApplication without routing through the current local document. Reuse the existing authenticated ShareCoordinator transport and only switch the Welcome workspace to the loaded document after successful application.

```cpp
// MacApplication is exposed in the root QML context as desktopApplication.
// WelcomeScreen activation:
desktopApplication.openSharedMap(entry.serverUrl, entry.mapId)
```
- [ ] **Step 4: Rebuild and run `application_test` plus `sharecoordinator_test`; verify success and failure paths.**

### Task 4: Build the compact, keyboard-operable three-section Welcome screen

**Files:**
- Modify: `qml/WelcomeScreen.qml`
- Modify: `qml/Main.qml`
- Modify: `qml/DocumentWorkspace.qml`
- Test: `tests/ui_test.cpp`

- [ ] **Step 1: Add UI assertions for New map, Local files, Shared maps, the two templates, Open file, and the keyboard-accessible rows; confirm current thumbnail-grid UI fails the new assertions.**
- [ ] **Step 2: Replace the large thumbnail grid with the compact responsive three-section layout.** Use three columns at width ≥1100, two columns with Shared maps spanning a row from 720–1099, and stacked sections below 720. Preserve the app toolbar/caption spacing.
- [ ] **Step 3: Add Blank, Client planner, and Meeting agenda actions; route the local list through `recentMaps()` and file selection through the existing picker; route shared rows through the app-level isolated-open method. Add sign-in, reconnecting, empty, and retryable error states based on ShareCoordinator state.

```qml
GridLayout {
    columns: home.width >= 1100 ? 3 : home.width >= 720 ? 2 : 1
    // Each section is a compact ColumnLayout; in the medium layout the
    // Shared maps section spans both columns; below 720 px each spans one.
}
```

- [ ] **Step 4: Keep Tab/Shift+Tab, arrow, Enter/Space, Escape, and Home/End behavior coherent across the three sections; update accessible names and skip disabled rows.**
- [ ] **Step 5: Rebuild `ui_test` and run `ctest --test-dir build-release-macos/arm64 -R '^(ui_smoke|application|sharecoordinator)$' --output-on-failure`; verify the three sections, templates, keyboard flow, and shared loading states.**

### Task 5: Verify the integrated Welcome workflow

**Files:**
- No new product files unless a failure requires a scoped fix.
- Test: focused Engine, ShareCoordinator, application, and UI test targets.

- [ ] **Step 1: Build `mindarchy engine_test sharecoordinator_test application_test ui_test --parallel 4` in `build-release-macos/arm64`.**
- [ ] **Step 2: Run `ctest --test-dir build-release-macos/arm64 --output-on-failure -R '^(engine|sharecoordinator|application|ui_smoke)$'`.**
- [ ] **Step 3: Run `python3 scripts/dev.py --build-dir build-release-macos/arm64 check`, then `git diff --check`; inspect only paths changed for this feature and leave prior dirty work untouched.**

## Self-review

- All visual, keyboard, template, account-scoping, persistence, open/failure, and local-recent requirements map to Tasks 1–5.
- The app-level shared-open route is introduced in Task 3 before QML consumes it in Task 4.
- History is written after successful state application, not on invitation or request start.
- Tests explicitly cover the five likely failures listed in Review Focus.
- No remote snapshots or secrets enter local history; no collaboration wire changes are planned.
