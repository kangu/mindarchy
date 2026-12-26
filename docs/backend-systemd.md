# Run Mindarchy Share as a system service

The [standalone package](../backend/selfhost/README.md) includes a systemd user
unit and an optional managed CouchDB container. Use the instructions here if you
prefer a system-wide service with a dedicated Linux account, root-owned code
and either embedded SQLite or an independently managed CouchDB.

## Install from a checkout

From the repository root, build a native Linux binary with Go or extract the
matching [server package](../backend/README.md#make-a-distributable-package).
The production binary needs no C compiler or Qt.

```sh
./backend/build.sh
sudo useradd --system --user-group --home-dir /var/lib/mindarchy --create-home \
  --shell /usr/sbin/nologin mindarchy
sudo install -d -o root -g root -m 0755 /opt/mindarchy/bin
sudo install -d -o mindarchy -g mindarchy -m 0700 /var/lib/mindarchy
sudo install -o root -g root -m 0755 backend/mindarchy-server /opt/mindarchy/bin/
sudo install -o root -g root -m 0755 backend/selfhost/share /opt/mindarchy/bin/
sudo install -o root -g root -m 0644 backend/systemd/mindarchy.service /etc/systemd/system/
```

With a prebuilt archive, skip the build and use its `mindarchy-server` and
`share` files in the two binary installation commands. Use the repository's
[system-wide unit](../backend/systemd/mindarchy.service) for this layout.
Skip account creation if the account already exists.

## Configure one backend

On a fresh installation create a protected configuration file. Preserve an
existing installation's file to keep its original catalog and login settings.

```sh
sudo install -d -o root -g mindarchy -m 0750 /etc/mindarchy
sudo test -e /etc/mindarchy/server.env || \
  sudo install -o root -g mindarchy -m 0640 /dev/null /etc/mindarchy/server.env
sudoedit /etc/mindarchy/server.env
sudo ln -s /etc/mindarchy/server.env /opt/mindarchy/bin/server.env
```

The service reads the file directly. Its symlink lets the admin launcher use
the same settings. Write plain literal `KEY=value` lines without quotes or
`export`. Set `MINDARCHY_SECURE_COOKIES=true` when serving through HTTPS.

For **Lite**, use an absolute path in the writable systemd state directory.

```ini
MINDARCHY_STORAGE=sqlite
MINDARCHY_SQLITE_PATH=/var/lib/mindarchy/mindarchy.sqlite3
MINDARCHY_LISTEN_ADDR=127.0.0.1:8080
MINDARCHY_SECURE_COOKIES=false
```

For **Full**, use the URL and administrator credentials for your private
CouchDB. Use HTTPS between hosts. The service must be able to create and secure
[map databases](per-map-databases.md) and install design documents.

```ini
MINDARCHY_STORAGE=couchdb
MINDARCHY_COUCHDB_URL=http://127.0.0.1:5984
MINDARCHY_COUCHDB_DATABASE=mindarchy-content
MINDARCHY_COUCHDB_USER=mindarchy_service
MINDARCHY_COUCHDB_PASSWORD=replace-with-your-existing-secret
MINDARCHY_LISTEN_ADDR=127.0.0.1:8080
MINDARCHY_SECURE_COOKIES=false
```

## Initialize and start

On a **new** server, initialize storage and create the first user. If you already
have a Mindarchy catalog and accounts, skip these two commands.

```sh
sudo -u mindarchy /opt/mindarchy/bin/share init
sudo -u mindarchy /opt/mindarchy/bin/share add-user alice
```

Start the service and verify both the listener and storage.

```sh
sudo systemctl daemon-reload
sudo systemctl enable --now mindarchy.service
sudo systemctl status mindarchy.service
sudo journalctl -u mindarchy.service -n 50 --no-pager
curl -fsS http://127.0.0.1:8080/healthz
curl -fsS http://127.0.0.1:8080/readyz
```

Follow the [HTTPS and client instructions](../backend/selfhost/README.md#5-give-collaborators-one-https-address)
for remote clients, using `sudo systemctl restart mindarchy` to apply changes.
Keep the database and plain HTTP ports private.

## Maintenance and upgrades

Run one active writer per installation. Stop it with `sudo systemctl stop mindarchy`
before a cold backup or applying history maintenance. Back up
`/etc/mindarchy/server.env` and either all of `/var/lib/mindarchy/` for Lite or
CouchDB's users, catalog, map databases and configuration for Full.

Admin commands run as the service user. For example, inspect history with
`sudo -u mindarchy /opt/mindarchy/bin/share maintenance -map MAP_ID`.
See [history retention](collaboration-scaling.md) before applying changes.

After backing up, install the new binary and retain the previous one until
readiness and a shared map have been checked.

```sh
sudo install -o root -g root -m 0755 backend/mindarchy-server /opt/mindarchy/bin/mindarchy-server.new
sudo mv /opt/mindarchy/bin/mindarchy-server /opt/mindarchy/bin/mindarchy-server.previous
sudo mv /opt/mindarchy/bin/mindarchy-server.new /opt/mindarchy/bin/mindarchy-server
sudo systemctl start mindarchy
curl -fsS --retry 5 --retry-connrefused http://127.0.0.1:8080/readyz
```
