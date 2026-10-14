# Share dialog, Node panel and app-wide UX fixes

## Initial Prompt
Proceed with the recommended updates one by one. Leave the "new map" alone.

(Follow-up to `2026-10-09T19-02-24+0300-adversarial-ux-review.md`.)

## Plan
1. Fix the two data-loss bugs first:
   - opening a shared map overwrote the current document;
   - unapplied notes were lost when the selection changed.
2. Server: add an account-name directory so invites can reject unknown names, and add a members endpoint so the app can show names instead of account hashes.
3. Client: friendly errors, a display name, a members list, and owner names.
4. Rebuild the Share dialog and the notifications popup. Make the toolbar Share button always share.
5. Reorganize the Node tab into Header / Content / Appearance / Actions. Tidy the style panel, and make the meeting fields safe.
6. App-wide fixes from the review (all except "New map"):
   - Quit, PNG export, toolbar and outline keyboard access;
   - theme colours, avatar contrast, the Coding Agent dialog;
   - date-entry discard, stale errors, the error banner;
   - captions, the zoom menu, the document name, shortcut tables and docs.
7. Update the affected tests, run the fast checks, the offscreen UI suite and the Go tests, then launch the new build.

## Implementation Summary

### Data-loss fixes
- **Shared maps no longer overwrite local work.**
  - New `ShareCoordinator::openSharedMap(mapId)` and `acceptInvitation(token)`. They join in place only when `canReplaceCurrentDocument()` is true: no attached map, no file path, no unsaved changes. Otherwise they emit `sharedMapWindowRequested(serverUrl, mapId)`.
  - On macOS this goes to `MacApplication::openSharedMap`, which uses a Welcome-hosted window. Elsewhere it starts a new process with `--welcome --share-server <url> --open-shared-map <id>`.
  - Welcome now hides once a shared map hydrates in that window.
  - All QML callers (Share dialog, notifications popup) use the guarded entry points.
- **Notes save automatically.**
  - New `Engine::setNodeNotes(id, text)`.
  - The notes editor commits on focus loss, and commits to the *previous* node before a selection change reloads it.
  - The "Apply notes" button was removed.

### Sharing server (`backend/`)
- `internal/sharing/directory.go`: `RememberAccountName`, `AccountName`, `Members`, and `ErrUnknownAccount`. The directory is persisted as immutable `account-name:<id>` records.
- Names are recorded on login and on each authenticated request (session and OIDC).
- `POST …/invites` answers `404 unknown_account` for names that never signed in. Raw `acct_` IDs remain accepted.
- New endpoint: `GET /v1/maps/{id}/members`.
- These now carry names:
  - `/v1/me` and the login response: `name`;
  - map listings: `OwnerName`;
  - `map_invitation` / `shared_map` events: `ownerName`.
- Tests:
  - unit: `directory_test.go`;
  - integration: `TestInviteUnknownNameAndMembersEndpoint`.

### Sharing client
- `ShareClient`:
  - `displayName`;
  - `members()` → `membersReady`;
  - the 404 on invite becomes a clear "No one named … has signed in" message;
  - `friendlyError()` maps HTTP and network failures to sentences, and the raw reason goes to the log.
- `ShareCoordinator`:
  - `displayName` and `members` properties, plus `refreshMembers()`, which runs on map change, sign-in and after an invite;
  - owner names in summaries;
  - human-readable rejection reasons in the status line.

### Share dialog (`qml/ShareDialog.qml`)
- **Header and status:** the title is Share "<map name>", with a status pill (coloured dot plus status text).
- **Signed out:**
  - the tabs are hidden;
  - the server is shown inline, with a Change… link;
  - the field is labelled "User name", and Enter moves to the password field.
- **This map, not shared:** an explanation card with Start sharing.
- **This map, shared:**
  - one invite row (name, role, Invite); Enter submits;
  - success says "<name> will see the invitation in Mindarchy";
  - the invitation code is a fallback card with Copy;
  - a "People with access" list shows names, roles and pending invitations;
  - "Stop syncing this map…" asks for confirmation inline.
- **Shared with me:**
  - rows show name, owner, role and an Open button; the tooltip explains when the map will open in a new window;
  - the empty state shows your user name with Copy;
  - the invitation-code row accepts Enter.
- **Feedback** is pinned above the footer with a dismiss button.
- **Footer:** "Signed in as …", Sign out (or "Forget login" for a saved login), and Done.
- The dialog uses only ShellTheme-mapped colours.

### Toolbar Share and notifications
- The Share button always opens Share. The unread badge, now clickable and accessible, opens the notifications popup.
- `SharedMaps.qml`:
  - themed colours and keyboard focus;
  - "Invitation from <owner> · you can edit";
  - "All shared maps…" opens the dialog on the Shared with me tab;
  - "Dismiss all".

### Node inspector
- **Header:** the plain-text title and node type, "N nodes selected" with guidance, or an empty-state hint.
- **Content** (single node only): Type and its options → Notes (with a visible field and an autosave hint) → Links & resources → Image placement → Meeting.
- **Appearance** is collapsible. In `NodeStylePanel`:
  - "Reset to theme" moved to the header row;
  - the sections are SHAPE & SIZE, FILL & BORDER, BRANCH and TEXT;
  - the Width field shows only when Fixed width is on;
  - Line and Embedded shapes explain why fill and border are disabled.
- **Actions:** Edit title and Fold/Expand, each with a shortcut tooltip, then a red outlined "Delete branch" / "Delete N branches" button.
- Section captions are unified across `NodeStylePanel`, `ResourcePanel`, `MeetingPanel` and `DateNodePanel`.
- **Meeting fields** are now loaded per node and saved when a field is left, via the new `Engine::updateNodeMeeting(id, …)`. A pending edit goes to the node it was typed for. Invalid dates and times show a hint.

### App-wide
- **File menu:** Quit (Exit on Windows) calls `controller.quitRequested()`.
- **PNG export:** "Export map as PNG…" renders the whole map offscreen through `renderMapPreview` (up to 4096 px), without overlays. Failure shows a red toast.
- **Toolbar keyboard access:** buttons use `Qt.TabFocus`. F6 focuses the toolbar, Left/Right move between buttons, and Escape returns to the canvas. The focus ring shows only for keyboard focus.
- **Outline toggle:** disabled below 545 px, with a "needs a wider window" label.
- **Outline:** keyboard navigation (Up/Down, Left/Right to fold, Return to edit, Esc), plus accessible roles and names.
- **Theme colours** now go through ShellTheme keys in `WelcomeScreen` (hover and card fills), `NodeTemplateDialog`, the coding toast and the window-control hovers.
- **PresenceStrip:** dark initials on pastel avatars, and accessible names.
- **CodingAgentDialog:**
  - the state label updates;
  - the copy is no longer vendor-specific;
  - Rotate access asks for confirmation and reports success.
- **DateEntryDialog:** Esc or Cancel on a modified entry asks first, with a second press to discard. Esc works from anywhere in the dialog.
- **Stale errors:** the date, template and resource dialogs only show errors raised after they opened.
- **Error banner:** dismissible, and stacked below the Focus breadcrumb bar.
- **Map tab:** captions explain why Spacing and Placement are disabled.
- **Toolbar Fold button:** disabled with no selection.
- **Zoom menu:** shows shortcut hints.
- **Tab context menu:** says "Close Tab".
- **Document name:** a compact version appears from 860 px; previously it was hidden below 1100 px.
- **Shortcut tables:** both were updated (`src/macwindow.mm` and `qml/KeyboardShortcuts.qml`):
  - toolbar F6 / Left / Right / Esc rows;
  - split-sentence row added on macOS; Windows label fixed to "Ctrl+Shift+J";
  - the split button's accessible name no longer includes the shortcut.
- **Docs:** `docs/controls.md` (Node tab layout, autosaved notes, outline keys, Theme tab name, Welcome focus, File menu, F6; the nonexistent B/I/U toolbar removed) and `docs/collaboration-protocol.md` (directory, members, `unknown_account`, safe opening).

### Tests updated
- `sharecoordinator_test`:
  - opening a shared map from a saved document requests a new window;
  - an untouched blank document joins in place.
- `ui_test`:
  - pending notes autosave to the original node;
  - the signed-in share flow (members list, Enter to invite, success copy, stop confirmation);
  - meeting fields commit on Return;
  - File → Quit emits `quitRequested`;
  - date-entry discard confirmation;
  - toolbar F6 / arrows / Esc and the keyboard-only focus ring.

### Verification
- `python3 scripts/dev.py check`: 17/17 passed.
- `ui_test` (offscreen, full): 73 passed, 0 failed, 3 skipped (these skips existed before).
- `go test ./...` in `backend/`: all packages pass, including integration.
- I looked at offscreen screenshots of the signed-out and signed-in Share dialog and of the Node tab.

### Not changed
- "New map" behaviour, as requested.
- The tab strip still hides when only one document is open. Showing it always would shift the canvas layout and the tab-strip geometry tests, so it needs a design decision.
- The server changes need a backend redeploy before invite validation, names and the members list work against `share.mindarchy.xyz`. Until then the client falls back: no members list, and owners show without names.

## Next Steps
1. Redeploy the sharing backend so the directory, members endpoint and `unknown_account` go live.
2. Decide whether the tab strip (with its "+") should show for a single document.
3. Optional: a "Remove access" action in People with access. This needs a server revoke endpoint; the client already handles `access_revoked`.
4. Optional: persist pending invitations server-side so the pending list survives restarts.
