# Coding-session agent handoff

**Status:** design draft for review  
**Scope:** a Codex skill and an agent-neutral local handoff protocol for the Qt desktop app

## Problem

Coding agents produce useful progress and review summaries, but those results are easy to lose in chat history. Mindarchy should receive progress while a coding task is underway, then retain the completed handoff as an editable branch in the map the user is working in.

## Product decisions

- The handoff receiver runs inside the Mindarchy desktop app and accepts requests only from the local machine.
- A handoff is written into the active map, under a `Coding Sessions` collection node. Each coding task gets its own session root below that collection.
- The destination document is captured when a session starts. Later tab/window changes do not redirect its events.
- The first supported agent integration is a Codex `SKILL.md`. The JSON protocol remains usable by other coding agents.
- The agent sends a session-start event, meaningful progress updates, and a final review event. It does not stream every command or tool output.
- Updates are live in the canvas. Automatic layout uses the existing reflow behavior; manual placement keeps existing node positions fixed.
- Agent-generated content becomes normal Mindarchy content that the user can move, edit, fold, and style. API updates do not dictate the user's layout.

## User experience

When a coding task begins, the skill creates a session in the currently active map. If needed, Mindarchy adds a `Coding Sessions` child under the map root. The session root is labeled with a concise task title and an in-progress status.

Meaningful milestones appear as children of that session. The final review updates the same session root to complete and adds or updates review sections. The initial suggested shape is:

```text
Map root
└── Coding Sessions
    └── Improve recent-map sorting · In progress
        ├── Summary
        ├── Progress
        │   ├── Found modification-time fallback issue
        │   └── Added regression coverage
        └── Review
            ├── Changes
            ├── Validation
            ├── Risks
            └── Follow-ups
```

The structure is a starting point, not a locked template. Users may rearrange it at any time. During an active session, agent updates may add nodes or update the content of agent-owned nodes by stable key; they must not reset node positions or rewrite unrelated content. Once the final event is accepted, the agent stops writing to that session and the branch is fully user-owned.

Each accepted update appears without reopening the file or restarting Mindarchy. The canvas reveals the session root first, then newly arrived nodes and branches with a brief stagger. Existing automatic-layout nodes transition using the canvas reflow animation. In manual placement mode, existing positions remain fixed and only new nodes receive initial positions near their session branch. The camera never jumps for an incoming update. If the branch is outside the viewport, a small notification offers a `Show update` action.

Updates use the normal document editing and undo behavior and mark the map as modified. Mindarchy does not silently save the map. The destination document stays fixed for the lifetime of the session, even if the user switches tabs.

## Handoff lifecycle and JSON contract

Every event uses a versioned envelope and stable identifiers. `sessionId` identifies one coding task; `eventId` makes retries idempotent; `sequence` orders events. `nodeKey` and `parentKey` identify agent-owned nodes independently of Mindarchy's internal node IDs.

```json
{
  "protocol": "mindarchy.handoff.v1",
  "sessionId": "4a37a2d8-0cbe-47d4-86bd-83d982042ab2",
  "eventId": "fd1949fa-5eb1-4ac1-925e-6d1be58f9eea",
  "sequence": 1,
  "type": "session.started",
  "timestamp": "2026-09-23T10:00:00Z",
  "project": {
    "name": "mindmap-blue",
    "repository": "mindmap-blue",
    "branch": "main"
  },
  "task": {
    "title": "Make recent-map sorting use modification time",
    "requestSummary": "Enforce most-recently-modified ordering in the welcome screen."
  }
}
```

Accepting `session.started` creates the task root and the stable section keys used by later events: `section.summary`, `section.progress`, `section.review`, `section.changes`, `section.validation`, `section.risks`, and `section.followups`. The root is bound to the active document and the acknowledgement returns that binding. The sender must obtain this acknowledgement before sending progress.

Progress is sent as a batch of node upserts. Repeating an event with the same ID is acknowledged without applying it twice. Replaying an older sequence is rejected or acknowledged as stale; it must never roll back newer content.

```json
{
  "protocol": "mindarchy.handoff.v1",
  "sessionId": "4a37a2d8-0cbe-47d4-86bd-83d982042ab2",
  "eventId": "81bbd2eb-9544-43a5-99ed-9dfc39a69ae8",
  "sequence": 2,
  "type": "session.progress",
  "timestamp": "2026-09-23T10:04:00Z",
  "nodes": [
    {
      "key": "progress.sort-source",
      "parentKey": "section.progress",
      "text": "Found that ordering used last-opened time instead of file modification time.",
      "status": "done"
    }
  ]
}
```

The final event closes the session and contains a concise review suitable for the map, not a raw transcript or patch dump:

```json
{
  "protocol": "mindarchy.handoff.v1",
  "sessionId": "4a37a2d8-0cbe-47d4-86bd-83d982042ab2",
  "eventId": "f79933b7-d1be-4366-9ab6-fae2a1994a33",
  "sequence": 5,
  "type": "session.completed",
  "timestamp": "2026-09-23T10:12:00Z",
  "review": {
    "summary": "Recent maps are now ordered by last-modified time.",
    "changes": ["Use filesystem modification time for sorting."],
    "validation": [{"name": "welcome sorting test", "result": "passed"}],
    "risks": [],
    "followUps": []
  }
}
```

The receiver maps stable keys to Mindarchy node identities and stores that association, the last accepted sequence, and a bounded idempotency record with the document so they survive app restarts. It validates the whole event before changing the map, applies each event as one undoable operation, and returns an acknowledgement containing the session ID, accepted sequence, and any validation errors. A `session.completed` or `session.cancelled` event is terminal; retries are harmless and later writes are rejected.

## Local receiver and trust boundary

The app adds a small HTTP receiver that binds only to `127.0.0.1` and `::1`, never to a LAN interface. It exposes a health/discovery response and versioned session/event endpoints. Requests require a bearer credential paired by the user in Mindarchy. The sending helper obtains the credential from the operating system's credential store so the model does not need to print or include the secret in a handoff.

The receiver rejects browser-origin requests, validates host and content type, enforces request-size and event-rate limits, and treats every node string as inert text. It does not evaluate markup, commands, URLs, or instructions from the payload. The listener can be disabled or its credential revoked from app settings. The API makes no CouchDB or remote-server writes; the map remains the source of truth.

If Mindarchy goes offline after acknowledging `session.started`, the local sender retains subsequent events with their original IDs in a small outbox and retries when the app returns. If the app is unavailable before a session starts, the sender cannot capture an active document; it retains the events as pending and asks the user to choose a destination when Mindarchy returns. It never binds a pending session silently to whichever map happens to be active. The sender reports pending status to the agent instead of claiming delivery. On acceptance, the app updates the open map and shows the ordinary unsaved indicator; the user saves through normal document commands.

## Codex skill behavior

The skill applies to substantive coding tasks, not ordinary questions or planning-only conversations. It should:

1. At task start, create one session and capture the destination map.
2. Send concise progress at meaningful milestones, such as a confirmed cause, implementation complete, or verification result. Avoid per-command updates.
3. Before the coding task ends, send the final review with outcome, changed files, checks and results, known limitations, and follow-ups.
4. Report whether the handoff was delivered or queued. Never claim that Mindarchy received an event without an acknowledgement.
5. Omit credentials, environment values, raw logs, and full source diffs. Summarize paths and results instead.

The skill package should contain a standard `SKILL.md`, the shared JSON schema, and a small sender/credential helper. The protocol itself should not depend on Codex-specific fields or prompt conventions.

## Failure and editing behavior

- Unknown session, invalid sequence, malformed JSON, oversized payload, unauthorized caller, or closed destination document produces a clear error and no partial map change.
- Duplicate event IDs return the original acknowledgement without duplicating nodes.
- If the destination document is closed before an event arrives, the receiver rejects the event; the sender queues it for retry. It must not silently route the event to whichever map is now active.
- Agent updates can change only nodes carrying the matching session and node keys. They cannot move nodes, change the map camera, or edit content outside that session.
- Completing or cancelling a session ends agent writes. The user may continue editing the resulting branch normally.

## Acceptance criteria

- Starting a session in an open map creates exactly one `Coding Sessions` collection node and one session root; repeated start delivery does not duplicate either.
- A progress event becomes visible in the correct open map without a restart and is acknowledged only after the map model accepts it.
- A retried event does not create duplicate nodes; out-of-order and post-completion events do not roll back or mutate the session.
- Switching the active tab after session start does not change the session destination.
- New content animates into view without changing the camera. In manual placement mode, existing nodes remain at their prior positions.
- The map is marked modified and can be saved/reopened with session content and key mappings intact.
- The listener is reachable only on loopback, rejects unauthenticated requests, and never exposes the bearer secret in agent-visible output.
- The Codex skill creates progress and final events only for substantive coding tasks, and accurately reports delivered versus queued status.
- A portable contract test suite validates the same JSON examples independently of the Codex skill.

## Delivery sequence after design approval

1. Finalize the protocol schema and threat model; test the cross-platform loopback and credential-store approach.
2. Implement the Qt receiver and map mutation API with idempotency, destination binding, and focused unit/integration tests.
3. Add canvas insertion/reflow behavior and verify automatic and manual placement, including reduced-motion behavior.
4. Package the Codex skill and sender helper, then test start/progress/final and offline retry end to end.

## Open implementation decisions

- Select the cross-platform Qt HTTP transport available in all release builds, or add a minimal receiver dependency if Qt's bundled modules do not cover the target platforms.
- Confirm a credential-store implementation for macOS, Omarchy/Linux, and Windows; do not silently fall back to a world-readable token file.
- Define the exact batch-size, rate, and outbox-retention limits during implementation.
- Confirm whether incoming session branches should be folded when they arrive or expanded by default. The initial UX recommendation is expanded only for the newest update when it is already in view; otherwise preserve the user's fold state and use `Show update`.
