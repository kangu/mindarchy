# Coding-session agent handoff Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Receive progress and final reviews from a Codex coding task through an authenticated loopback API and display them as an animated, editable branch in the user's active Mindarchy map.

**Architecture:** A versioned event parser validates session-start, progress, completion, and cancellation events. The selected document's Engine applies each accepted event atomically and persists stable agent-node keys and deduplication state in the `.omm` document. A loopback-only Qt TCP HTTP endpoint routes events to the document captured at session start; a bundled CLI sender reads its token from the existing OS credential-store implementation, queues unavailable events, and is invoked by a portable Codex skill. Canvas updates use existing automatic reflow and preserve all prior manual positions and camera state.

**Tech Stack:** C++20, Qt 6 Core/Network/Qml/Quick/Test, existing Engine and collaboration credential store, Python 3 for skill contract tests, Codex `SKILL.md`.

**Spec:** `docs/specs/coding-session-agent-handoff.md`

## Global Constraints

- Bind only to `127.0.0.1` and `::1`; never listen on a LAN interface.
- Require bearer authentication for handoff writes and keep the token in the OS credential store.
- Treat all event strings as inert text; do not evaluate payload content.
- Use a versioned protocol with stable session, event, and node keys; duplicate retries must not duplicate nodes.
- Capture the destination document on session start and never silently route later events to another active document.
- Do not silently save the map; use normal undo and modified-document behavior.
- Never move the camera or existing nodes in manual placement mode when an event arrives.
- Do not transmit credentials, environment values, raw logs, or full source diffs in agent handoffs.
- Keep progress concise and meaningful; do not send per-command updates.

## Review Focus

- Malformed, unauthorized, or oversized HTTP events must cause no partial map mutation; exercise parser and server rejection paths.
- Duplicate, stale, out-of-order, and post-completion events must not duplicate or roll back nodes; exercise persistent idempotency across save/reopen.
- A closed destination or active-tab switch must not redirect an event; exercise document binding through the application host.
- Adding nodes in manual placement mode must preserve existing coordinates and camera state; exercise Engine and canvas behavior.
- App unavailability before and during a session must preserve events without guessing a destination; exercise CLI outbox replay and explicit destination choice.

---

## File map

- Create `src/handoff/handoffprotocol.h/.cpp` for event types, JSON parsing, validation, and acknowledgement serialization.
- Create `src/handoff/handoffserver.h/.cpp` for the loopback TCP listener, bounded HTTP framing, authentication, and event routing.
- Create `src/handoff/handoffsettings.h/.cpp` for listener state, pairing token creation/revocation, endpoint discovery, and outbox settings.
- Modify `src/engine.h/.cpp` to apply session events atomically, persist agent keys/session metadata, and expose the resulting node IDs to the UI.
- Modify `src/macapplication.h/.cpp` to own one receiver and resolve the document captured by a session-start event.
- Create `qml/CodingAgentDialog.qml`; modify `resources.qrc`, `qml/DocumentWorkspace.qml`, `qml/DesktopMenus.qml`, and `src/macwindow.mm` to make pairing and revocation reachable on Linux, Windows, and macOS.
- Modify `src/canvas.h/.cpp` and `qml/DocumentWorkspace.qml` only for identifying/revealing new session nodes and offering `Show update`; keep animation based on existing geometry transitions.
- Modify `CMakeLists.txt` to add the receiver sources, `mindarchy-handoff` CLI target, and focused tests.
- Create `tools/mindarchy-handoff/main.cpp` for secure event submission and durable retry queue handling.
- Create `skills/mindarchy-handoff/SKILL.md`, `skills/mindarchy-handoff/schema/handoff-v1.schema.json`, and `skills/mindarchy-handoff/tests/test_contract.py` for Codex instructions, the portable contract, and contract checks.
- Create focused tests under `tests/handoffprotocol_test.cpp`, `tests/handoffserver_test.cpp`, `tests/handoffsettings_test.cpp`, and a new `tests/codingsession_test.cpp` target.
- Add pairing/revocation and `Show update` UI coverage to `tests/ui_test.cpp` and platform menu coverage to `tests/macapplication_test.mm` where the native menu is involved.

## Interfaces

`HandoffEvent` is the validated protocol model:

```cpp
enum class HandoffEventType { Started, Progress, Completed, Cancelled };
struct HandoffNode {
    QString key;
    QString parentKey;
    QString text;
    QString status;
};
struct HandoffEvent {
    QString sessionId;
    QString eventId;
    qint64 sequence = 0;
    HandoffEventType type = HandoffEventType::Started;
    QDateTime timestamp;
    QString projectName;
    QString repository;
    QString branch;
    QString taskTitle;
    QString requestSummary;
    QVector<HandoffNode> nodes;
    QJsonObject review;
};
bool parseHandoffEvent(QByteArrayView json, HandoffEvent *event, QString *error);
QJsonObject handoffAcknowledgement(const QString &sessionId, qint64 sequence,
                                   const QString &status, const QString &error = {});
```

`Engine::applyHandoffEvent(const HandoffEvent &, QString *error)` runs on the GUI thread, returns success only after atomic validation/application, and stores `sessionId`, destination node, stable node-key mapping, last sequence, and a bounded idempotency record in the document. `HandoffServer` receives a resolver callback from `MacApplication` that maps a session to its captured `Engine`; it never falls back to the current active Engine for a progress event.

The HTTP routes are `GET /v1/status`, authenticated `GET /v1/documents`, `POST /v1/coding-sessions` for a start event, and `POST /v1/coding-sessions/{sessionId}/events` for progress/terminal events. Start binds to the app's active document at receipt. If the app was offline when the start was queued, the sender must list open documents and require an explicit document selection before replay; it may not guess.

`mindarchy-handoff send EVENT.json` reads endpoint and credential settings, sends the event, and exits nonzero unless it receives an accepted or safely queued acknowledgement. `mindarchy-handoff documents` lists available document IDs and titles; `mindarchy-handoff flush --document DOCUMENT_ID` retries unbound queued start events only after that explicit choice, preserving event IDs and order. The skill calls this CLI without printing credential material.

### Task 1: Define and validate the portable event protocol

**Files:**
- Create: `src/handoff/handoffprotocol.h`
- Create: `src/handoff/handoffprotocol.cpp`
- Create: `tests/handoffprotocol_test.cpp`
- Create: `skills/mindarchy-handoff/schema/handoff-v1.schema.json`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces `HandoffEvent`, `parseHandoffEvent(QByteArrayView, HandoffEvent *, QString *)`, and `handoffAcknowledgement(...)` exactly as declared above.
- Parser limits: 256 KiB per event; at most 128 node upserts per event; required non-empty session/event IDs; positive sequence; bounded UTF-8 text fields; exact supported `protocol` and `type` values.
- Progress nodes must reference either a known default section key or another node key in the same event. Reject cycles, duplicate keys in a batch, unsupported fields, and non-object JSON.

- [ ] **Step 1: Write failing C++ protocol tests**

Create tests for one valid start, progress, completion, and cancellation event. Add rejection tests for malformed JSON, missing `eventId`, zero sequence, unsupported version, duplicated node keys, unknown parents, cycles, and a body exceeding 256 KiB.

```cpp
void HandoffProtocolTest::rejectsProgressWithUnknownParent() {
    HandoffEvent event;
    QString error;
    const QByteArray body = R"({"protocol":"mindarchy.handoff.v1","sessionId":"s1","eventId":"e1","sequence":2,"type":"session.progress","nodes":[{"key":"n1","parentKey":"missing","text":"update"}]})";
    QVERIFY(!parseHandoffEvent(body, &event, &error));
    QVERIFY(error.contains("parent"));
}
```

- [ ] **Step 2: Run the test and confirm the expected failure**

Run: `cmake --build build-release-macos/arm64 --target handoffprotocol_test && ctest --test-dir build-release-macos/arm64 -R '^handoffprotocol$' --output-on-failure`

Expected: configuration/build initially fails because the target and parser do not exist.

- [ ] **Step 3: Implement the C++ parser and JSON Schema**

Parse with `QJsonDocument`, validate event-specific fields and limits before constructing `HandoffEvent`, and emit stable validation messages. Define the same required fields, bounds, node-parent structure, and event types in the JSON Schema. The C++ parser is authoritative at runtime; do not accept payloads merely because they match the schema document.

- [ ] **Step 4: Run focused protocol tests**

Run: `cmake --build build-release-macos/arm64 --target handoffprotocol_test && ctest --test-dir build-release-macos/arm64 -R '^handoffprotocol$' --output-on-failure`

Expected: all valid variants parse and every invalid input is rejected with a non-empty error.

### Task 2: Apply session events atomically and persist node keys

**Files:**
- Modify: `src/engine.h`
- Modify: `src/engine.cpp`
- Create: `tests/codingsession_test.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `HandoffEvent` from Task 1.
- Produces: `Engine::applyHandoffEvent(const HandoffEvent &, QString *error)`, plus a read-only method for finding the created session root by `sessionId` for canvas notification.
- A start creates the collection node if missing, creates one session root and default sections, and records the current document identity. Progress upserts only matching session/node keys. Completion/cancellation writes a terminal status. Every accepted event is one undo transaction.

- [ ] **Step 1: Write failing Engine tests**

Test start creates exactly one collection/session root, progress appends beneath the referenced section, duplicate delivery adds no nodes, out-of-order delivery does not change node text, completion rejects later writes, and save/reopen preserves session mappings.

```cpp
void CodingSessionTest::duplicateProgressDoesNotDuplicateNodes() {
    Engine engine(nullptr, Engine::InitialContent::Blank);
    QString error;
    QVERIFY(engine.applyHandoffEvent(startEvent("s1", 1), &error));
    const auto event = progressEvent("s1", "e2", 2, "progress.cause", "Found the ordering bug");
    QVERIFY(engine.applyHandoffEvent(event, &error));
    const int count = engine.nodeCount();
    QVERIFY(engine.applyHandoffEvent(event, &error));
    QCOMPARE(engine.nodeCount(), count);
}
```

- [ ] **Step 2: Run the test and observe the feature-missing failure**

Run: `cmake --build build-release-macos/arm64 --target codingsession_test && ctest --test-dir build-release-macos/arm64 -R '^codingsession$' --output-on-failure`

Expected: target configuration/build fails because Engine has no coding-session API.

- [ ] **Step 3: Implement transactional session mutations**

Add serializable agent ownership metadata to the document model. Validate that every referenced session is active and every parent belongs to that session. Build the candidate node state and metadata first, then call one `checkpoint()` and replace the state only after all checks pass. New nodes use Mindarchy-generated internal IDs; stable `nodeKey` values remain in persisted metadata. Preserve manual offsets on existing nodes and initialize only new nodes near their parent.

- [ ] **Step 4: Verify persistence, undo, and state conflicts**

Run: `cmake --build build-release-macos/arm64 --target codingsession_test && ctest --test-dir build-release-macos/arm64 -R '^codingsession$' --output-on-failure`

Expected: the created branch survives `.omm` save/reopen; one undo removes exactly the last accepted event; malformed batches leave serialized document bytes unchanged; completed sessions reject mutation.

### Task 3: Add the loopback receiver and device pairing

**Files:**
- Create: `src/handoff/handoffserver.h`
- Create: `src/handoff/handoffserver.cpp`
- Create: `src/handoff/handoffsettings.h`
- Create: `src/handoff/handoffsettings.cpp`
- Modify: `src/macapplication.h`
- Modify: `src/macapplication.cpp`
- Create: `qml/CodingAgentDialog.qml`
- Modify: `qml/DocumentWorkspace.qml`
- Modify: `qml/DesktopMenus.qml`
- Modify: `src/macwindow.mm`
- Modify: `resources.qrc`
- Modify: `CMakeLists.txt`
- Create: `tests/handoffserver_test.cpp`
- Create: `tests/handoffsettings_test.cpp`

**Interfaces:**
- Consumes: `parseHandoffEvent`, `handoffAcknowledgement`, and `Engine::applyHandoffEvent`.
- Produces: `HandoffServer::start()`, `HandoffServer::stop()`, `HandoffServer::endpoint()`, and `HandoffSettings::ensureCredential(QString *error) -> bool`, `credential(QString *error) -> QByteArray`, `revokeCredential(QString *error) -> bool`; an accessible settings dialog displays listener state and supports enable/disable/rotate.
- Bind explicitly to IPv4 loopback and IPv6 loopback. Use a bounded HTTP/1.1 parser with a 16 KiB header limit, one `Content-Length` body per connection, reject transfer encoding, close each connection, and cap the body at the protocol limit.
- Start delivery resolves the active document once and persists the binding. Later events resolve only through stored session state.
- Reuse the existing platform credential vault (`systemShareCredentialStore`) under a distinct fixed local-handoff service key; never write the bearer value to QSettings or logs.

- [ ] **Step 1: Write failing server tests for bind, auth, and atomic rejection**

Use `QTcpSocket` against an ephemeral server port. Verify loopback address, unauthenticated `401`, wrong token `401`, valid start `202`, malformed JSON `400`, oversized body `413`, rejected browser `Origin`, and no mutation after rejected events.

```cpp
void HandoffServerTest::rejectsUnauthenticatedStart() {
    HandoffFixture fixture;
    const auto response = fixture.post("/v1/coding-sessions", validStartJson(), {});
    QCOMPARE(response.status, 401);
    QCOMPARE(fixture.engine.nodeCount(), 1);
}
```

- [ ] **Step 2: Run the tests and verify expected failures**

Run: `cmake --build build-release-macos/arm64 --target handoffserver_test && ctest --test-dir build-release-macos/arm64 -R '^handoffserver$' --output-on-failure`

Expected: build fails because receiver classes and test target do not exist.

- [ ] **Step 3: Implement bounded HTTP framing and credential pairing**

Use `QTcpServer`/`QTcpSocket` without adding an optional Qt HTTP module. Reject malformed request lines, duplicate or invalid content lengths, chunked transfer encoding, non-loopback clients, unsupported methods/routes, invalid hosts, and oversized headers/body. Generate at least 256 bits of random credential material, store it using the OS credential store, and expose enable/disable/rotate actions through `HandoffSettings`.

- [ ] **Step 4: Attach the receiver to the application and captured document**

Own one receiver from `MacApplication`. On session start, resolve the active `MacDocumentWindow`, call Engine, and retain that document identity for subsequent events. If the document closes, return a destination-closed response; do not resolve to the newly active tab. Keep the receiver on the GUI event loop and do not block while reading sockets.

- [ ] **Step 5: Run focused server and settings tests**

Run: `cmake --build build-release-macos/arm64 --target handoffserver_test handoffsettings_test ui_test && ctest --test-dir build-release-macos/arm64 -R '^(handoffserver|handoffsettings|ui_smoke)$' --output-on-failure`

Expected: auth, framing, body limits, route binding, keychain read/write/revoke, and no-partial-mutation tests pass.

### Task 4: Reveal live updates in the canvas without disturbing the user

**Files:**
- Modify: `src/canvas.h`
- Modify: `src/canvas.cpp`
- Modify: `qml/DocumentWorkspace.qml`
- Modify: `tests/canvas_test.cpp`
- Modify: `tests/ui_test.cpp`

**Interfaces:**
- Consumes: Engine's session-root notification and `changed` signal.
- Produces: a canvas method to request `Show update` for a session root and a small QML notification while the destination map is visible.
- Existing nodes must remain in place for manual layouts; no event may modify camera pan or zoom.

- [ ] **Step 1: Write failing canvas/UI tests**

Create a manual map, record all existing node rectangles and camera values, apply a start/progress event, and verify all recorded values remain unchanged. Add a UI test that an offscreen session update presents `Show update` and does not trigger `ensureVisible` automatically.

```cpp
void CanvasTest::handoffPreservesManualGeometryAndCamera() {
    Engine engine;
    engine.setManual(true);
    MindCanvas canvas;
    canvas.setEngine(&engine);
    QHash<int, QRectF> before;
    for (auto it = engine.nodes().cbegin(); it != engine.nodes().cend(); ++it)
        before.insert(it.key(), it.value().rect);
    const QPointF pan(canvas.panX(), canvas.panY());
    const qreal zoom = canvas.zoom();
    QString error;
    QVERIFY(engine.applyHandoffEvent(startEvent("s1", 1), &error));
    for (auto it = before.cbegin(); it != before.cend(); ++it)
        QCOMPARE(engine.nodes().value(it.key()).rect, it.value());
    QCOMPARE(QPointF(canvas.panX(), canvas.panY()), pan);
    QCOMPARE(canvas.zoom(), zoom);
}
```

- [ ] **Step 2: Run focused tests and confirm expected failures**

Run: `cmake --build build-release-macos/arm64 --target canvas_test ui_test && ctest --test-dir build-release-macos/arm64 -R '^(canvas|ui)$' --output-on-failure`

Expected: compilation/test fails because no handoff reveal notification exists.

- [ ] **Step 3: Implement live reveal and `Show update`**

Use Engine's new-node set to animate only incoming nodes/edges. Retain existing automatic reflow duration/easing; stagger newly visible descendants briefly, bounded to avoid long animations for batches. In manual mode, preserve prior rectangles and camera exactly. Add a non-modal notification with a button that explicitly focuses the session root; never focus it automatically.

- [ ] **Step 4: Verify automatic, manual, and reduced-motion behavior**

Run: `cmake --build build-release-macos/arm64 --target canvas_test ui_test && ctest --test-dir build-release-macos/arm64 -R '^(canvas|ui)$' --output-on-failure`

Expected: no camera changes until explicit `Show update`; manual geometry unchanged; automatic layout transitions; reduced-motion preference suppresses stagger while applying content immediately.

### Task 5: Provide a secure sender CLI and durable outbox

**Files:**
- Create: `tools/mindarchy-handoff/main.cpp`
- Create: `tools/mindarchy-handoff/outbox.h/.cpp`
- Create: `tests/handoffsender_test.cpp`
- Modify: `CMakeLists.txt`
- Modify: platform install/package rules for macOS, Linux, and Windows

**Interfaces:**
- Consumes: the protocol parser/schema and the existing credential vault.
- Produces: `mindarchy-handoff send EVENT.json`, `documents`, and `flush --document DOCUMENT_ID`.
- The CLI obtains endpoint metadata from a user-private config file and obtains the token only from the OS credential vault. Secret values are never printed or included in an error message.
- Queue events under the existing app support data directory with restrictive file permissions, preserve event IDs and order, and remove an event only after an accepted/duplicate acknowledgement. A queued start event stays unbound until the user chooses one of the IDs returned by `documents` and passes it to `flush --document`.

- [ ] **Step 1: Write failing sender/outbox tests**

Test accepted acknowledgement removes the event, network failure preserves it, retry sends the same event ID, duplicate acknowledgement clears it, and credential failure does not print token-like contents.

```cpp
void HandoffSenderTest::networkFailureRetainsSameEventForRetry() {
    Outbox outbox(tempDirectory());
    const QByteArray event = validProgressJson("event-stable");
    QVERIFY(outbox.enqueue(event));
    QCOMPARE(outbox.flush([](const QByteArray &) { return SendResult::NetworkError; }), 0);
    QCOMPARE(outbox.pending().size(), 1);
    QCOMPARE(outbox.pending().first(), event);
}
```

- [ ] **Step 2: Run tests to observe expected missing-target failure**

Run: `cmake --build build-release-macos/arm64 --target handoffsender_test && ctest --test-dir build-release-macos/arm64 -R '^handoffsender$' --output-on-failure`

Expected: build fails because the sender and outbox do not exist.

- [ ] **Step 3: Implement sender, secure credential access, and outbox**

Use `QCoreApplication`, `QNetworkAccessManager`, and `systemShareCredentialStore`. Persist only versioned event JSON and endpoint metadata; use `QSaveFile` for atomic queue changes. Return machine-readable status to the skill (`accepted`, `queued`, or `rejected`) while keeping the credential private.

- [ ] **Step 4: Verify retry and credential handling**

Run: `cmake --build build-release-macos/arm64 --target handoffsender_test && ctest --test-dir build-release-macos/arm64 -R '^handoffsender$' --output-on-failure`

Expected: queued events replay once in order and are removed only after safe acknowledgement.

### Task 6: Package the Codex skill and verify the portable contract

**Files:**
- Create: `skills/mindarchy-handoff/SKILL.md`
- Create: `skills/mindarchy-handoff/schema/handoff-v1.schema.json`
- Create: `skills/mindarchy-handoff/tests/test_contract.py`
- Modify: `README.md` or developer documentation with installation/setup steps

**Interfaces:**
- Consumes: `mindarchy-handoff send` and `flush` from Task 5.
- Produces: a Codex skill that starts one session for substantive implementation tasks, emits concise milestone events, and posts a final structured review.
- Skill output includes delivery state and never claims unacknowledged events were received.

- [ ] **Step 1: Write failing portable schema contract tests**

Use Python's standard library to load the JSON Schema and documented start/progress/final examples. Assert examples parse as JSON and the schema declares the matching version, required identifiers, event types, node limits, and required review sections. Runtime acceptance/rejection remains covered by the C++ parser tests, so the contract test does not need an undeclared JSON-Schema package.

```python
def test_documented_progress_example_has_stable_parent_and_event_ids():
    event = json.loads(PROGRESS_EXAMPLE)
    assert event["protocol"] == "mindarchy.handoff.v1"
    assert event["eventId"] and event["sessionId"]
    assert event["nodes"][0]["parentKey"] == "section.progress"

def test_schema_declares_all_terminal_event_types():
    schema = json.loads(SCHEMA.read_text())
    assert schema["properties"]["type"]["enum"] == [
        "session.started", "session.progress", "session.completed", "session.cancelled"
    ]
```

- [ ] **Step 2: Run the contract test before adding the skill**

Run: `python3 -m unittest discover -s skills/mindarchy-handoff/tests -v`

Expected: tests fail because the schema and skill package do not exist.

- [ ] **Step 3: Implement schema, examples, and Codex instructions**

Define the same event and size limits as Task 1. In `SKILL.md`, scope use to substantive coding tasks; create at task start; send only meaningful checkpoints; send final summary, changes, validation results, risks, and follow-ups before task completion; omit secrets, environment values, raw logs, and full diffs; accurately report queued versus delivered status.

- [ ] **Step 4: Run portable tests and a local end-to-end session**

Run: `python3 -m unittest discover -s skills/mindarchy-handoff/tests -v`

Then start Mindarchy, pair the CLI, send start/progress/final fixtures, switch map tabs between events, close/reopen the destination after saving, and flush one queued event. Confirm each event appears once under the original `Coding Sessions` root.

### Task 7: Run scoped and release-relevant verification

**Files:**
- Modify: `CMakeLists.txt` to include all focused targets in the fast test tier.
- Modify: `docs/specs/coding-session-agent-handoff.md` only if implementation decisions change.
- No unrelated formatting or broad source refactors.

- [ ] **Step 1: Build focused test targets**

Run: `cmake --build build-release-macos/arm64 --target handoffprotocol_test codingsession_test handoffserver_test handoffsettings_test handoffsender_test canvas_test ui_test --parallel 4`

Expected: every target builds on the current platform.

- [ ] **Step 2: Run focused CTest tests**

Run: `ctest --test-dir build-release-macos/arm64 --output-on-failure -R '^(handoffprotocol|codingsession|handoffserver|handoffsettings|handoffsender|canvas|ui_smoke)$'`

Expected: zero failures; include test names and platform-specific exclusions in the implementation report.

- [ ] **Step 3: Run project fast tests and inspect the feature diff**

Run: `python3 scripts/dev.py --build-dir build-release-macos/arm64 check`, then `git diff --check` and inspect every changed path. Do not stage or commit unrelated pre-existing workspace modifications.

Expected: all fast tests pass; diff contains only this feature's implementation, tests, packaging, and documentation.

## Self-review

- **Spec coverage:** receiver bind/auth/body limits and credential lifecycle: Task 3; event schema and atomic validation: Task 1; session tree, persistence, idempotency, terminal state, undo: Task 2; animation/manual placement/camera behavior: Task 4; offline retry: Task 5; Codex lifecycle and portable schema: Task 6; end-to-end acceptance: Tasks 6–7.
- **Placeholder scan:** all tasks identify named files, interfaces, commands, expected outcomes, and concrete test behavior; no `TBD` or generic "write tests" steps remain.
- **Type consistency:** `HandoffEvent`, `parseHandoffEvent`, acknowledgement serialization, Engine apply method, and sender commands are defined once in Interfaces and consumed consistently in later tasks.
- **Review focus coverage:** unauthorized/malformed/oversized events in Tasks 1 and 3; retries/order/terminal persistence in Tasks 1–2 and 5; closed destination/tab switch in Tasks 3 and 6; manual geometry/camera in Task 4; offline queue/destination choice in Task 5.

## Execution notes

The current checkout already has unrelated uncommitted changes, including modifications to `CMakeLists.txt`, `src/engine.*`, `src/macapplication.*`, `src/canvas.*`, and tests. During implementation, preserve them and do not stage whole modified files or commit unrelated hunks. This plan should be executed in the current checkout unless the user requests a separate clean worktree and first reconciles those changes.
