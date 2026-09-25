# Compact Welcome Screen and Shared Map History

## Goal

Make the Welcome screen a compact starting point for creating a map, reopening a local map, or returning to a map shared with the signed-in account. Preserve the existing local-map workflow, keyboard operation, and account isolation.

## User experience

The Welcome screen becomes a compact, responsive dashboard with three clearly labeled sections:

1. **New map** offers a Blank map and two actual starter maps:
   - **Client planner**: a client root with Work hours and Meeting agendas branches, plus a small set of editable prompts for client work.
   - **Meeting agenda**: a meeting root with editable sections for goals, agenda topics, decisions, and follow-ups.
2. **Local files** shows a compact list of recent local maps, their modified dates, and an Open file action. Selecting a row opens that local file. Missing files remain visibly unavailable and can be located through the file picker.
3. **Shared maps** shows recently opened shared maps for the signed-in account, newest-opened first. Each row shows the map title, owner when known, and last-opened time. Selecting a row fetches the latest map from its server and opens it in a new document workspace, leaving any existing local or shared document untouched.

At widths of 1100 px and above, the sections appear in three columns. Between 720 and 1099 px, use two columns with Shared maps spanning the full row; below 720 px, stack the sections in the same order. The layout should fit common laptop screens without large preview cards or excessive empty space. Keep clear focus indication, screen-reader labels, and keyboard navigation: Tab/Shift+Tab moves through actions and rows, arrows move within row groups, and Enter/Space activates the focused item. Escape focuses New map. Existing Open and New map shortcuts continue to work.

The shared section distinguishes empty, signed-out, connecting, and failed states. If no account is signed in, explain that sign-in is needed to open shared maps and offer the existing sharing/login flow. If a remembered session is reconnecting, show saved rows but disable opening until the server is reachable. If access was revoked or a map was deleted, show an error and keep the history entry so the user can understand what happened; do not silently remove it.

## Shared-map history and opening behavior

Persist only the map identifier and display metadata needed to show history: server URL, account name, map ID, title, owner/role when available, and last-opened timestamp. Store history in local application settings, scoped with the same server-URL-plus-account identity hash already used by sharing notifications. Keep the list bounded to the 15 most recently opened shared maps. Reopening an existing entry updates its timestamp and metadata rather than duplicating it.

Record an entry only after the initial shared-map snapshot is successfully fetched and applied. Merely receiving an invitation, accepting an invite without loading the map, or clicking a row that fails to open must not count as a successful open. Starting a shared map from the Welcome screen creates a separate document workspace and asks its ShareCoordinator to join/fetch that map. The Welcome screen must not attach the map to or overwrite another active document.

Do not persist remote document snapshots, collaboration operation logs, authentication cookies, access tokens, or passwords in the shared-history settings. Each open fetches current server state through the existing sharing transport and saved-login mechanism. Shared maps therefore require the account to be authenticated and the server to be reachable; the Welcome screen may show cached names while reconnecting but does not promise offline map contents.

## Component responsibilities

- `WelcomeScreen.qml` owns the compact three-section layout, recent local/shared row presentation, template choices, empty/error messaging, and keyboard focus behavior.
- `Engine` exposes a focused welcome-template creation operation for the two starter documents as ordinary editable mind maps. Templates must not depend on network state.
- `ShareCoordinator` owns account-scoped recent shared-map metadata, recording a successful map open and exposing the list plus a request to reopen an entry.
- `MacApplication` (the cross-platform application host despite its legacy name) creates an isolated document workspace for a requested shared map, routes the request to its ShareCoordinator, and reports load failures to the Welcome screen without switching or mutating an existing document.
- Existing `RecentDocuments` and its modification-date ordering remain the source for the Local files section. Do not duplicate its persistence or change its sort semantics as part of this feature.

## Data and error flow

When the Welcome screen refreshes, it reads local recents from the existing Engine API and shared recents from the active account-scoped sharing state. Share login restoration and map-summary refresh may complete asynchronously; the UI must react to their existing change signals without polling.

When the user opens a shared history row, the application creates a new document workspace, configures the stored server and map identity, then joins and fetches the map. A successful initial snapshot applies to that workspace and records the history entry. A failure leaves existing work untouched, presents a clear retryable message, and closes or returns the unused loading workspace to Welcome without persisting an unsuccessful open.

When account or server identity changes, do not mix history rows across identities. The current identity displays its own recent history. Signing out hides account-specific rows from the active list but does not delete them; signing back into the same identity restores them. Changing server or account selects the corresponding scoped list.

## Scope boundaries

- No offline snapshot cache for shared maps.
- No new server endpoints or changes to the collaboration wire protocol.
- No changes to ordinary local recent-map behavior, document format, map tabs, or welcome-window lifecycle beyond routing shared-map opens into a new workspace.
- No new onboarding, template marketplace, or user-configurable template editor.

## Verification

- Welcome UI tests cover the three sections, compact/responsive layouts, keyboard navigation, local file opening, template activation, and empty/signed-out/connecting/error states.
- Template tests verify the resulting maps contain the expected editable nodes and open as normal documents.
- Sharing tests verify history is recorded only after successful snapshot application; is ordered by last-opened time; deduplicates repeat opens; is bounded to 15; and remains isolated by server/account identity.
- Application tests verify opening a shared history row creates a separate workspace, fetches into that workspace, and leaves the active local map and its content unchanged. Failure tests verify that no history entry is recorded and that existing work is untouched.
- Run focused Welcome, sharing, and application tests plus the fast test tier on macOS. Do not run native window-management tests unless a specific platform interaction requires them.
