# Mindarchy Share

[Install a standalone server](selfhost/README.md) with **Lite** (embedded SQLite)
or **Full** (CouchDB). Both use the same Go server, account commands, HTTP API
and live rooms. The desktop user selects a server URL and signs in as usual.

## Make a distributable package

From the repository root, use Python 3 and the Go version in [go.mod](go.mod)
or newer. No Qt build, C compiler or Docker daemon is needed for packaging.

```sh
python3 backend/package.py
```

This writes `mindarchy-share-linux-amd64.tar.gz` and
`mindarchy-share-linux-arm64.tar.gz` with individual `.sha256` files in
`dist/share-server/`. Use `--arch amd64` or `--arch arm64` for one target,
and `--output-dir PATH` for another destination. Distribute the matching
archive and checksum together. Each archive contains one static server binary,
a launcher, the installation guide, Caddy and systemd examples, the Full
Compose file, build information and license notices. The build includes only
the listed files. It never bundles local settings, accounts or map data.

## Develop from a checkout

```sh
cd backend
./build.sh
export MINDARCHY_STORAGE=sqlite
export MINDARCHY_SQLITE_PATH="$PWD/data/mindarchy.sqlite3"
./mindarchy-server init
./mindarchy-server add-user alice
./mindarchy-server add-user bob
./run.sh
```

The foreground listener defaults to `127.0.0.1:8080`. Use Ctrl+C to stop.
`build.sh` updates both native executables without restarting a running service.
`build-linux-x64.sh` cross-builds just the two Linux x86-64 binaries under
`../dist/linux-x64/` or `MINDARCHY_LINUX_OUTPUT_DIR`.

The binaries read the environment. `run.sh` also sources a trusted local
`.env` file if present, or a filename passed as its only argument. That file
overrides exported values. For the other commands, export the settings in
the same shell. To load [a trusted shell-format file](.env.example) once,
use `set -a; source .env; set +a` in Bash. Keep it private with `chmod 600 .env`.
The standalone `share` launcher instead reads literal values from `server.env`.

| Variable | Behavior |
|---|---|
| `MINDARCHY_STORAGE` | `sqlite` for Lite or `couchdb` for Full. Defaults to `couchdb` for existing deployments. |
| `MINDARCHY_SQLITE_PATH` | Defaults to `data/mindarchy.sqlite3` relative to the process working directory. Use an absolute path for system services. |
| `MINDARCHY_COUCHDB_URL` | Defaults to `http://127.0.0.1:5984`. The package manages a separate instance on loopback port 15984. |
| `MINDARCHY_COUCHDB_DATABASE` | Defaults to `mindarchy-content`. Keep your current catalog on upgrade. |
| `MINDARCHY_COUCHDB_USER`, `MINDARCHY_COUCHDB_PASSWORD` | Required for Full. Use a private service account able to create and secure databases, install indexes and manage users. |
| `MINDARCHY_LISTEN_ADDR`, `MINDARCHY_SECURE_COOKIES` | Defaults to `127.0.0.1:8080` and `false`. Enable secure cookies behind an HTTPS proxy. |
| `MINDARCHY_OIDC_ISSUER`, `MINDARCHY_OIDC_AUDIENCE` | Optional bearer-token verification. Set both or neither. Desktop login uses username and password. |
| `MINDARCHY_READ_TIMEOUT`, `MINDARCHY_WRITE_TIMEOUT`, `MINDARCHY_IDLE_TIMEOUT` | Go durations, defaulting to `15s`, `15s` and `60s`. |

For a fresh CouchDB instance, run `./mindarchy-server init` once. For an
existing installation keep the catalog, databases and accounts, stop the old
writer and restart with the same settings. The server ensures indexes on
startup. Lite initializes its file automatically. Neither option migrates
the other engine's data. See [per-map CouchDB storage](../docs/per-map-databases.md)
and [system-wide systemd installation](../docs/backend-systemd.md).

`mindarchy-server maintenance` accepts the same flags as the existing
`mindarchy-maintenance` command for either engine. Stop the active server before
applying a checkpoint or collection. See [retention and live editing](../docs/collaboration-scaling.md).

## Verify

On Linux, smoke-test a built archive matching your CPU. This checks its checksum,
launcher, file permissions, Lite account commands and recovery from interrupted
setup in an isolated directory. It does not start Docker.

```sh
# From the repository root, use arm64 instead on ARM64
./scripts/test-share-package.sh dist/share-server/mindarchy-share-linux-amd64.tar.gz
```

```sh
# From backend/
go test -race ./cmd/mindarchy-* ./integration ./internal/{app,auth,config,couch,httpapi,liveops,protocol,rooms,sharing,sqlite,storage}
go vet ./cmd/mindarchy-* ./integration ./internal/{app,auth,config,couch,httpapi,liveops,protocol,rooms,sharing,sqlite,storage}
```

The SQLite workflow runs by default. To run both engines, point
`MINDARCHY_TEST_COUCHDB_URL`, `MINDARCHY_TEST_COUCHDB_USER` and
`MINDARCHY_TEST_COUCHDB_PASSWORD` at a **disposable** CouchDB instance and run
`../scripts/test-collaboration-couchdb.sh`. The tests initialize system databases,
create temporary users and maps, and remove their test accounts and databases.
Never use a live instance. The shared test exercises password changes, offline
invitation delivery, viewer and editor roles, presence, durable edits, restart,
history collection and retry. The optional [Qt workflow](../docs/collaboration-protocol.md#desktop-sharing-integration-test)
runs with `MINDARCHY_UI_TEST` set to the absolute path of `ui_test`.

The full repository suite, `go test -race ./...` and `go vet ./...`, also
includes the legacy Automerge fixture and requires a C toolchain. These tests
were verified with Go 1.25.5. Go 1.27.4 rejects embedded bitcode in the pinned
Automerge archives. The production server, maintenance commands and package
builder have no dependency on that native fixture.
