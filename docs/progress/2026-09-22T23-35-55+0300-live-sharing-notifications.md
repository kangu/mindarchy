# Live shared-map notifications

## Initial Prompt

> I want to make it so that when i am logged in with an account and a map gets shared with me, I get a little notification bubble next to the Share icon which when clicked, would allow me to quickly open that mindmap without using the link code

> Don't do periodic refreshes, establish a websocket connection to the server if logged in and obtain update from there

## Plan

1. Reuse the existing “Shared with me” map summaries and Share toolbar control.
2. Add a cookie-authenticated account-level WebSocket alongside the existing map-room socket; do not poll for updates.
3. Push account-scoped invitation events from the Go server. On notification click, accept the invitation in the background and open the map; push accepted-map events to the recipient’s other devices.
4. Persist seen and unread map IDs per account/server, but keep invitation tokens in memory only. Clear notifications when opened or dismissed.
5. Add transport, coordinator, and server integration coverage, document the event protocol, and build/check the Qt app.

## Proposed Next Steps

- Restart the running Go service to load the newly built binary and enable `/v1/events`.
- Launch the newly built Qt app on two signed-in devices. Invite one account from a third session, verify the recipient gets a badge, click it to accept/open, and confirm the other recipient device can open the map from its notification.
- Keep using invitation codes when the recipient is offline; account events are currently live-only and are not stored as a durable inbox.

## Implementation Summary

- Added authenticated `/v1/events` WebSockets. Clients subscribe with an installation ID and reauthenticate on keepalive frames; reconnects use exponential backoff. The Share dialog may still refresh on explicit user action, but there is no periodic map refresh.
- The Go service now sends account-targeted `map_invitation` events when an owner invites an account and `shared_map` events after access is accepted. The acceptance device is excluded from the latter event to avoid duplicating the map it just opened. Invitations remain account-bound, and the notification accepts them without manual code entry.
- Added a Share toolbar badge and anchored notification popup with direct map opening, invitation acceptance, dismissal, and a shortcut into the Share dialog. Seen/unread state is per server/account; tokens stay in memory and are cleared on acceptance, dismissal, and sign-out.
- Updated `docs/collaboration-protocol.md` and added Qt transport/coordinator tests plus an authenticated Go integration test for recipient routing, other-device delivery, and sender-device exclusion.
- Validation: `python3 scripts/dev.py build` passed; `python3 scripts/dev.py check` passed 12/12 fast tests; `python3 scripts/dev.py ui` passed the offscreen UI suite; `go test ./...` passed; `backend/build.sh` built the server and maintenance binaries. The running Go server was left untouched.
