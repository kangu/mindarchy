# Adversarial UX review — Share dialog, Node inspector, app-wide

## Initial Prompt
Do a thorough adversarial review of the application and find places where features/UI can be improved. I specifically want to make the Share dialog more user friendly. The Node side panel could also benefit from better organizing.

## Plan
1. Read `qml/ShareDialog.qml`, `qml/SharedMaps.qml`, the toolbar Share button and its wiring in `qml/DocumentWorkspace.qml`.
2. Trace the sharing backend (`src/collaboration/sharecoordinator.*`, `shareclient.cpp`, `backend/internal/httpapi`, `backend/internal/sharing`) to see what the UI could use but doesn't, and what failure paths reach the user.
3. Read the Node tab of the inspector (`DocumentWorkspace.qml` ~1110–1190) and its sub-panels (`NodeStylePanel`, `ResourcePanel`, `MeetingPanel`, `DateNodePanel`).
4. Run a parallel read-only review of the rest of the QML UI, then spot-check its top claims.
5. Record the findings, ranked, with concrete fixes. Review only: no code changed, no rebuild needed.

## Implementation Summary (findings)

### A. Share dialog

**A1 — Critical: opening a map from "Shared with me" overwrites the current document.**
`ShareDialog.qml:251` and the `SharedMaps` popup (`DocumentWorkspace.qml:398`) call `share.joinSharedMap(id)` on the current window's coordinator. `handleMapStateReady` → `applyRemote` → `Engine::loadDocumentBytes(state, m_engine->documentPath())` (`sharecoordinator.cpp:650-668`, `engine.cpp:1598-1612`):
- replaces all nodes with no unsaved-changes prompt;
- keeps the **local file path**, so the next ⌘S writes the shared map over the user's `.omm`;
- resets `m_savedBytes`, so unsaved local edits are discarded silently.

Fix: open shared maps in a new tab/window (as the Welcome path in `macapplication.cpp:415` already does), or at minimum run the close/save prompt and clear `documentPath` before loading.

**A2 — The invitee can't find their own account ID.** The "Shared with me" empty state says "Ask someone to invite your account", but the ID is hidden under the collapsed *Connection settings* (`:305-316`). There is also no Copy button. Show "Your account ID · Copy" next to the signed-in line.

**A3 — Invitations to typos "succeed".** `Service.Invite` (`backend/internal/sharing/service.go:221`) never checks that the account exists. The dialog says "Invitation ready" and the token goes nowhere. Validate on the server (404 → "No account named X on this server").

**A4 — The copy tells users to do manual work the system already does.** The server pushes a `map_invitation` event to the invitee (`httpapi/server.go:332`), which shows up in their notifications. The dialog still says "Copy the code below and send it to your collaborator". Change the copy to: "*X* will see the invitation in Mindarchy. If they don't, send them this code." Then demote the code to a fallback.

**A5 — No "People with access" list.** `GET /v1/maps/{id}` already returns the map's `ACL`. The owner can't see who has access, at which role, or which invites are still pending. Add a list that shows each person and their role. Revoking access would need a new endpoint; the client already handles `access_revoked`.

**A6 — Server choice is buried, but sign-in needs it first.** A user who needs a custom server has to know to expand *Connection settings* before signing in. When signed out, show "Server: host · Change" inline above the account field.

**A7 — Terminology drift.** The dialog says "Account name" (sign-in), "account ID" (invite and the settings field), and "Collaborator's account ID". Pick one term.

**A8 — Tabs are shown while signed out.** Both tabs then render only the sign-in form, so switching tabs looks like it does nothing. Hide the TabBar until the user is signed in.

**A9 — Feedback can appear off-screen.** The `shareFeedback` label sits at the bottom of the scrolling body (`:329`), far from the button that produced it. Show feedback inline under the action, or next to the footer status.

**A10 — Raw technical errors reach the user.**
- `shareclient.cpp:299` produces messages like "invite failed: Host requires authentication".
- The footer status shows codes such as "Changes saved locally · quota_exceeded" (`sharecoordinator.cpp:734`).

Map these to human sentences, and keep the code in a tooltip or the log.

**A11 — Enter does nothing in the invite and join fields.** `inviteAccount` and `joinToken` have no `onAccepted` handler. In the `account` field, Enter doesn't move to the password field.

**A12 — "Disconnect this map" has no confirmation and an unclear name.** It sits inside *Connection settings*. Rename it "Stop syncing this map", add a confirm step, and move it into the "This map" section.

**A13 — Sign out is the first control in the dialog.** It sits at the top on both tabs. Move it into an account footer row together with the account ID.

**A14 — The toolbar Share button changes meaning.** When there are unread shared maps, it opens the notification popup instead of the Share dialog (`DocumentWorkspace.qml:640-647`). Make the button always open Share, and make the badge open the notifications.

**A15 — "Shared with me" rows show only the name.** Rows are plain Buttons. Show the owner and role (the data is already in the summary), and the unread state. Move the "Have an invitation code?" field under a disclosure.

**A16 — SharedMaps popup.** Its colors are hardcoded, so it doesn't follow the light theme. It has no `focus: true`. Its "Dismiss" clears all notifications without saying so.

**Proposed Share dialog layout**
```
Share "<map title>"                           ● Live / Offline / Syncing
[This map] [Shared with me]                   (tabs only when signed in)
── signed out ──
  Server: mindarchy.example · Change
  Account ID / Password / [Sign in]
── This map, not shared ──
  Uploads this map to <server> so you can invite people.  [Start sharing]
── This map, shared ──
  [account ID______] [Can edit ▾] [Invite]   ← Enter submits
  People with access
    you (owner) · alice (editor) · bob (viewer, pending)
  Fallback: invitation code [••••] [Copy]
  Stop syncing this map…
── Shared with me ──
  Map name — shared by alice · Can edit · New        [Open in new tab]
  ▸ Have an invitation code?
── footer ──
  Signed in as radu · Copy ID · Sign out                         [Done]
```

### B. Node inspector panel

**B1 — Unapplied notes are lost when the selection changes.** `notes.syncNotes()` (`DocumentWorkspace.qml:1176-1183`) replaces the text as soon as `selectedId` changes. Notes are committed only on save or close, not on selection change. Autosave on blur or on selection change, then drop the "Apply notes" button.

**B2 — The order is wrong.** Content (Notes, Links) comes after ~25 style controls. "Edit title" sits in the middle of the style section, and "Delete selected branch" sits directly under "Apply notes" with no destructive styling or confirmation.

**B3 — No header or empty state.** With nothing selected, the tab just fades to 0.65 opacity. With several nodes selected, Notes, Links and Type are disabled and nothing explains why. Add a header: the node title plus a kind chip, "3 nodes selected — appearance only", or "Select a node to edit it".

**B4 — Meeting fields accept invalid input silently.** They apply on every keystroke that happens to form a valid date, which can flood the undo stack. Invalid input gets no feedback. Apply on `editingFinished` and show validation.

**B5 — Inconsistent section headers.** The panels use `Caption`, `NodeStylePanel.Section` and inline `Label`s for headers, each with slightly different styling. Use one component.

**B6 — Cramped controls.** The inspector has a fixed width of 274px. `ColorField` puts a label, a 36px swatch and a 105px hex field on one line. "Fixed width" plus a disabled Width spinbox could be a single control: an "Auto width" toggle that reveals the spinbox.

**Proposed Node tab structure**
1. **Header**: title (elided) + kind chip, or the multi-select / empty state.
2. **Content** (single selection): Type (Text/Task/Date) and its options · Notes (autosaved) · Links & resources · Image placement · Meeting.
3. **Appearance** (collapsible, works on multi-selection, "Reset to theme" in the header): Shape & size → Fill & border → Text (font, face, B/I/U/S, alignment, color) → Branch.
4. **Actions** (footer): Fold/Expand · Delete branch (destructive style, shortcut hint).

### C. App-wide (reviewer findings; top ones spot-checked)
1. File → "Quit Mindarchy" calls `requestClose(true,false)`, which closes the window and doesn't quit (`DocumentWorkspace.qml:586-590`). **Confirmed.**
2. "New map" calls `newDocumentRequested()`, which opens a Welcome window, not a blank map (`:564-568`). **Confirmed.**
3. Export PNG grabs only the visible viewport, overlays included, and gives no feedback when the grab fails.
4. The toolbar can't be reached by keyboard (`ToolbarButton` has `focusPolicy: Qt.NoFocus`), so the File/Add key handlers are dead code.
5. Toggle outline appears to do nothing below 545px. The outline itself is mouse-only.
6. Hardcoded or unmapped colors break the light theme in `SharedMaps`, `NodeTemplateDialog`, `WelcomeScreen` hover states, the coding toast and the window controls.
7. PresenceStrip: white initials on pastel fills, about 1.3:1 contrast, and no accessible names.
8. CodingAgentDialog: the state label calls a `Q_INVOKABLE` inside a binding, so it never updates. The copy mentions "Codex". "Rotate access" has no confirmation. **Label confirmed.**
9. DateEntryDialog: Esc discards a modified entry without asking. Dialogs show a stale global `controller.error`.
10. The error banner can't be dismissed and overlaps the Focus bar. The export-failure toast is green.
11. The shortcut table shows "Ctrl/Cmd+Shift+J", repeats rows and is missing Quit. `docs/controls.md` describes a B/I/U toolbar that doesn't exist and has other drift.
12. Discoverability:
    - Spacing and Placement are disabled with no reason given.
    - The document name is hidden below 1100px.
    - The tab strip and its "+" button are hidden when only one document is open.

## Next Steps
1. Fix A1 (shared map overwrites the local document) and B1 (lost notes) first. Both are data-loss bugs.
2. Restructure ShareDialog to the proposed layout: A2, A4, A6–A15 are client-only.
3. Add server-side account validation (A3) and expose ACL/pending invites (A5).
4. Reorganize the Node tab into Header / Content / Appearance / Actions.
5. Fix the Quit and New map labels or behavior, the light-theme colors, and the KeyboardShortcuts table, together with `src/macwindow.mm`.
