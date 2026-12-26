# Collaboration Protocol v1

The desktop sends durable CRDT changes to the Go service over HTTPS or the
authenticated WebSocket session. The server assigns the authenticated account;
an account identity must never be accepted from a client envelope.

## Submit envelope

`Submit` is JSON with exactly these fields:

| Field | Type | Requirement |
|---|---|---|
| `version` | integer | Must be `1` |
| `mapId` | UUID string | Target map |
| `deviceId` | UUID string | Stable per account/device/session actor |
| `counter` | positive integer | Monotonic per account/map/device |
| `hash` | lowercase SHA-256 hex | Digest of decoded `changes` |
| `changes` | base64 string | Non-empty CRDT update, at most 1 MiB decoded |

Unknown or duplicate fields, trailing JSON, malformed IDs, empty updates and
hash mismatches are rejected before native collaboration decoding. Base64 is
standard padded encoding. The encoded payload is bounded before decoding.

## Outcomes

Errors use a stable machine-readable code: `unsupported_version`,
`invalid_message`, `too_large`, `counter_reuse`, `missing_dependencies`,
`access_revoked`, `resync_required`, `quota_exceeded`, or `undo_conflict`.
The authenticated account, authorization decision and map head are server-side
state and are not decoded from `Submit`.

An accepted update is not considered committed until its immutable batch is
reachable from the map head in the configured SQLite or CouchDB store. A receipt contains the device ID,
counter, hash and committed sequence. Retrying the same device/counter/hash is
idempotent; reusing a counter with different bytes is a `counter_reuse` error.

The JSON envelope is separate from causal sync messages. Receiving a sync
message never acknowledges or persists an edit.

## Live WebSocket messages

On the production `/v1/maps/{mapId}/live` socket, the server sends `hello`
followed by the current roster, then broadcasts to every peer in the room,
including the sender.

`committed` carries the receipt plus the committed change bytes so peers apply
the state without an extra fetch:

| Field | Type | Meaning |
|---|---|---|
| `type` | string | `committed` |
| `receipt` | object | Device ID, counter, hash and committed sequence |
| `state` | base64 string | Committed change bytes (snapshot payload) |
| `sender` | string | Authenticated account that submitted the change |

`presence` carries the room roster. Any incoming message from a peer refreshes
its presence TTL (10 seconds); a background sweep broadcasts the updated
roster whenever membership changes, and the joining peer receives it right
after `hello`:

| Field | Type | Meaning |
|---|---|---|
| `type` | string | `presence` |
| `accounts` | string array | Sorted live account IDs in the room |

A peer that was pruned from the roster is re-added (and re-broadcast) the
next time it sends any message. Clients MUST emit `{"type":"presence"}`
data messages at an interval shorter than the 10 second TTL to stay on the
roster while idle; the server also refreshes presence on every message,
including submits.

Identity and role are re-verified on every received message; a failed check
answers `rejected` with code `access_revoked` and closes the socket.

## Account sharing events

Signed-in desktop clients also open `/v1/events` with the authenticated
`AuthSession` cookie. The client starts the socket with
`{"type":"subscribe","deviceId":"<installation-id>"}` and sends
`{"type":"keepalive"}` every 15 seconds. The server authenticates the
subscription and re-checks the account on each keepalive. Connections reconnect
with exponential backoff; there is no periodic shared-map polling.

The server registers the account socket before reading its pending invitations.
The first frame is `ready` with an array of active `invitationIds`. A
`map_invitation` frame follows for each pending invitation. Owners can invite
offline recipients. Each sign-in or reconnect repeats this delivery until the
invitation is accepted, replaced or expires seven days after issue. If the
inbox cannot be read, the server closes the socket for retry.

Each event carries `mapId`, `name`, `owner`, `ownerName`, `role`, `invitationId`,
`expiresAt` (Unix seconds) and `token`. Live delivery uses the original code.
On reconnect the token is an account-bound reference of the form
`inbox.<mapId>.<invitationId>`. The original code is never saved in plaintext.
The desktop deduplicates by invitation ID, shares pending invitations across
windows and stores only fingerprints of dismissed IDs alongside its existing
read state. **Mark all read** clears the badge and leaves the invitations in
**Shared maps**.

Only **Accept** submits `POST /v1/invites/{token}/accept`. The current map head
must still offer that invitation to the authenticated account. Granting the
role and removing the offer happen in a single revision. Other devices for
that account receive `shared_map` after acceptance. The accepting device opens
the map directly. A pending invitation alone grants no access to map contents.

The owner can still copy a code for private delivery. A code issued before
inbox support can be used manually until it expires. The desktop also supports
older servers that omit `automaticDelivery` from the invite response and
`invitationIds` from the handshake.

### Account directory, invite validation and members

Account IDs are derived one-way from user names, so the server keeps a small
immutable directory (`account-name:<accountId>` → name). Entries are written
whenever an account signs in or makes an authenticated request.

- `POST /v1/maps/{mapId}/invites` with a user name that has never signed in to
  the server answers `404 {"error":"unknown_account"}` instead of issuing a
  token nobody could accept. Raw `acct_…` IDs are still accepted. A successful
  response includes `token` and `automaticDelivery: true`. A second invitation
  replaces the pending offer. Existing members return `409 already_member`.
- `GET /v1/maps/{mapId}/members` (any member) returns
  `[{accountId, name, role, pending?}]`, sorted with the owner first, then
  editors, then viewers, then pending invitations. Pending entries come from
  the map head and survive a server restart.
- `GET /v1/me` and the session login response include `name`. Map listings
  carry `OwnerName`, and `map_invitation`/`shared_map` events carry
  `ownerName`. The desktop shows these names instead of account hashes.

Opening a shared map, or accepting an invitation, from a window that holds
local work never replaces that document. The coordinator joins in place only
when the window has an untouched, unsaved blank map. Otherwise it emits
`sharedMapWindowRequested`. The desktop host uses a Welcome window and waits
for authentication and a valid map before showing the document.

### Desktop sharing integration test

Build the `ui_test` target, then run the following from the repository root.
The test uses the real Qt sheet and HTTP and WebSocket handlers with in-memory
storage, temporary preferences and synthetic accounts. It covers live
acceptance, a returning recipient with a remembered login, reconnects,
view-only access and two-way editing.

```sh
cmake --build build --target ui_test
(cd backend && MINDARCHY_UI_TEST="$PWD/../build/ui_test" go test -count=1 -run '^TestDesktopSharing$' ./integration)
```

## Two-peer network milestone

The first executable milestone uses a loopback HTTP transport under
`/v1/test/maps/{mapId}/changes`. It is a test harness, not the production
sharing API: it accepts an authenticated test-account header, commits opaque
change payloads in sequence, and lets two peers poll committed events. The
integration test proves that two independent clients on a network connection
receive each other's committed changes exactly once and can resume from a
sequence cursor.

It intentionally does not merge opaque payloads. Native Automerge
interoperability and deterministic map projection must pass before this
harness becomes the production WebSocket/CRDT path.
