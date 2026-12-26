# Host Mindarchy Share on a VPS

Use the [standalone installation guide](../backend/selfhost/README.md). The same
guide ships in the release archive and covers server setup, account creation,
Caddy HTTPS and WebSockets, connecting the desktop app, backups and upgrades.

- **Lite** uses a local SQLite file. Run `./share setup lite` in the extracted package.
- **Full** provisions a private CouchDB container and its system databases, catalog
  and indexes with `./share setup full`. You can also [use an existing CouchDB](../backend/selfhost/README.md#use-an-existing-couchdb).

Both variants use `./share add-user NAME` and `./share serve`. Users select
the same HTTPS address in Mindarchy. Only the server administrator needs to
know which database is in use.

To produce the archives from source, see [building Mindarchy Share](../backend/README.md).
For a dedicated Linux service account see [systemd deployment](backend-systemd.md).
For storage details see [per-map CouchDB databases](per-map-databases.md) and
[history retention](collaboration-scaling.md).
