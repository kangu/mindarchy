# Standalone Mindarchy Share server

## Initial Prompt

I want to package the share server components into its own separate package with a guide for people to install on their own servers. provide a "full" option with couchdb setup for the full experience, and also a "lighter" sqlite maybe only option for people that don't want to install the full couchdb but still want the same experience. make the two variants work the same in terms of the experience of the end user

## Plan Followed

1. Trace the existing desktop protocol, session handling, map storage, inbox and live rooms.
2. Share the storage and authentication contracts and add an embedded SQLite implementation.
3. Package the server, account and maintenance commands, CouchDB setup, service configuration and installation guide.
4. Verify the same desktop workflow, persistence, reconnects and maintenance against both databases.
5. Check the release contents and checksums, test clean installs and restore backups on a second architecture.

## Proposed Next Steps

Publish the matching archive and checksum together when distributing a server release. Existing CouchDB operators can keep their catalog and credentials. Moving an installation between storage engines would require a separate data migration.

## Implementation Summary

[Mindarchy Share](../../backend/selfhost/README.md) ships independently of the desktop app. Each Linux archive supports both `./share setup lite` and `./share setup full`. Lite stores accounts, sessions, maps, invitations and operation receipts in a private SQLite database. Full provisions a private CouchDB container and initializes the system databases, catalog and indexes. Administrators can also connect to an existing CouchDB.

Both use the same sign-in endpoint, account IDs, permission checks, invitation inbox, live rooms and maintenance commands. The account tools support private password entry, duplicate protection and password resets. The [installer guide](../../backend/selfhost/README.md) includes setup, HTTPS, WebSockets, systemd, desktop onboarding, backups, restores and upgrades. No production service was changed by this task.

[The packager](../../backend/package.py) builds static Linux x86-64 and ARM64 archives in `dist/share-server/` with matching SHA-256 files, build information and license notices. Two builds were byte-identical. [Archive checks](../../scripts/test-share-package.sh) covered both targets, including interrupted setup, private settings and missing databases.

All 83 top-level Go tests passed with the race detector, a disposable CouchDB and the offscreen desktop test enabled. Vet passed. The full suite used Go 1.25.5 for the legacy native Automerge fixture. Production components and the packages were built and checked with Go 1.27.4. The project's 18 fast tests passed.

The three-account desktop workflow passed on both backends on ARM64 and in an x86-64 Linux guest. Five separate Full catalogs and one Lite database in the guest also passed 540 authenticated reads with matching saved edits, roles and identities. Direct x86-64 execution under [QEMU user-mode translation](https://go.dev/wiki/MinimumRequirements) on ARM intermittently crashed in the Go HTTP client. Use the archive matching the host CPU. Full-system virtualization passed the same workflow.

Docker Compose used a local rootless Podman socket with CouchDB 3.5.4. Checks covered creating accounts with tagged email addresses, Unicode passwords, offline invitation delivery, accepting permissions, viewer restrictions, editing, reconnecting, password changes and history collection. Cold backups of both backends restored with their original map IDs, content and access. Local Caddy checks verified HTTPS, secure cookies and both WebSocket endpoints.
