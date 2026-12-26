# Per-map CouchDB storage

In the [Full edition](../backend/selfhost/README.md), new maps get a dedicated database named
`<owner_account_id>_<map_id>`, for example
`acct_abc_12345678-1234-1234-1234-123456789abc`.

The user ID is Mindarchy's stable account ID, not the display name or the current
collaborator's account. Inviting more people does not create additional databases.
The name is derived only on the server and remains stable. Unsupported identity
characters are rejected rather than silently renamed into a collision.

## What lives where

Each map database contains its authoritative head/permissions, initial snapshot,
live batches, operation receipts, invitation bodies, checkpoint snapshots and
history-cleanup records. Existing batching and retention behavior is unchanged.

`MINDARCHY_COUCHDB_DATABASE` remains the central catalog. For new maps it holds:

- The map ID → database route and owner.
- Candidate membership metadata used by “Shared with me.”
- Invitation token-hash → map routing metadata, without invitation permissions.
- Invitation candidates keyed by recipient, expiry and map ID. The catalog view
  `mindarchy-invitations-v1` is installed on server startup.
- Non-content provisioning intents for interrupted database setup.

The catalog does not receive new maps' snapshots or editing history. Its membership
index is deliberately a superset: candidates are published before the authoritative
map ACL is updated, and every result is checked against the map's current head.
A failed grant cannot expose a map; revocation takes effect even if an old candidate
remains indexed. Listing costs one head lookup per candidate, and revoked candidates
can accumulate; this is not a claim of constant-cost listing at arbitrary scale.

An unexpired invitation candidate points to the map head containing the
current invitation ID, recipient, role and expiry. The server checks that head
on reconnect and again on acceptance. Accepting grants the role and removes
the pending invitation in one revision. A stale catalog candidate cannot
grant access or bring back a consumed invitation. Lookups exclude expired
candidates, and later map writes prune them. Older maps stored directly in
the catalog use the same view over their own heads.

## Access and provisioning

Clients continue to use the Go HTTP/WebSocket API; no Qt change is required.
The Go service's CouchDB credentials must have permission to create databases and
configure `_security` (normally a CouchDB server administrator). Map databases
restrict direct access to the service account/server administrators. Application
memberships and editor/viewer distinctions remain enforced by Go.

Provisioning records intent in the catalog, creates the database, writes a unique
ownership marker, configures its security and only then publishes the route.
Retries verify the marker before touching an existing database. A failure after
marker creation can resume using the same map identity. The narrow interruption
between database creation and marker writing requires operator inspection of the
`provision:<map_id>` intent; the server does not adopt or delete an unverified
database automatically. Provisioning metadata and abandoned intents are retained
for inspection; this change installs no orphan cleanup job. A new HTTP create
request still creates a new map identity—it is not an idempotent creation endpoint.

CouchDB naming and security references:
[database API](https://docs.couchdb.org/en/stable/api/database/common.html),
[database security](https://docs.couchdb.org/en/stable/api/database/security.html).

## Existing maps and deployment

Existing shared maps remain in their current database. Reads, edits, invitations
and maintenance transparently use legacy storage when the catalog head has no
per-map route. No automatic migration, deletion or copying of user data occurs.

Stop the old Go server, then run:

```sh
cd backend
./build.sh
./run.sh
```

Use your existing environment or `backend/.env`. The catalog database must already
exist. Do not run old server binaries against catalog routes created by this version.
Run one active Go server per catalog; routing caches assume routes are immutable.

The rebuilt `mindarchy-maintenance` resolves each map's database automatically.
Stop the Go server before checkpoint/collection as documented in
[collaboration scaling](collaboration-scaling.md). Backups must include the catalog
and the relevant map databases together, since the catalog contains their routes.

Per-map databases provide separate backup, compaction and administrative units.
They also add per-database resource overhead; they do not inherently make CouchDB
faster. Production capacity and latency under large database counts remain to be
measured. Bare-metal CouchDB is supported; Docker is not required.

## Verification

`go test -race ./...` covers name validation and provisioning failure/retry behavior.
The opt-in `TestRealCouchDBSeparateMapDatabases` and
`TestRealCouchDBPerMapWebSocket` tests use the existing CouchDB test environment
variables and disposable databases. They cover physical isolation, legacy coexistence,
pagination, invitations, revocation, multi-client live editing and restart-safe
receipts. No production maps are used by these tests.
