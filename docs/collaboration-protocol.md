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
reachable from the map head in CouchDB. A receipt contains the device ID,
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

When an owner invites an account that currently has an account-events socket,
the server sends that account a `map_invitation` event containing the map ID,
name, owner account, role and invitation token. The invitation remains
account-bound and must still be accepted by the authenticated recipient. The
desktop keeps the token in memory and accepts it when the recipient opens the
notification; the recipient does not need to copy or type a link code. The
acceptance response opens the map on that device. Other devices for the account
receive `shared_map` after acceptance and can open the newly accessible map
directly. The device that accepted the invitation is excluded from this second
event to avoid a duplicate notification.

Account events are delivered to active WebSocket connections and are not a
durable inbox. If the recipient is offline when an invitation is sent, the
existing invitation-code flow remains available. The desktop also loads the
account's accessible map list when signing in or when the user explicitly
refreshes the Share dialog.

### Account directory, invite validation and members

Account IDs are derived one-way from user names, so the server keeps a small
immutable directory (`account-name:<accountId>` → name). Entries are written
whenever an account signs in or makes an authenticated request.

- `POST /v1/maps/{mapId}/invites` with a user name that has never signed in to
  the server answers `404 {"error":"unknown_account"}` instead of issuing a
  token nobody could accept. Raw `acct_…` IDs are still accepted.
- `GET /v1/maps/{mapId}/members` (any member) returns
  `[{accountId, name, role, pending?}]`, sorted with the owner first, then
  editors, then viewers, then pending invitations. Pending entries come from
  the server's in-memory invitation table and disappear after a restart. The
  invitation token itself stays valid.
- `GET /v1/me` and the session login response include `name`. Map listings
  carry `OwnerName`, and `map_invitation`/`shared_map` events carry
  `ownerName`. The desktop shows these names instead of account hashes.

Opening a shared map, or accepting an invitation, from a window that holds
local work never replaces that document. The coordinator joins in place only
when the window has an untouched, unsaved blank map. Otherwise it emits
`sharedMapWindowRequested`. On macOS that opens a new Welcome-hosted window;
elsewhere it starts a new process with `--open-shared-map <id>`.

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
