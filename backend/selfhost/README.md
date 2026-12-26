# Self-host Mindarchy Share

One Linux package runs either edition. **Lite** is the simplest choice for a
single server. **Full** gives administrators a CouchDB catalog and separate
databases for new maps. People using Mindarchy get the same sign-in, invitations,
shared maps, editor and viewer roles, presence, live edits and reconnect behavior.

| | Lite | Full |
|---|---|---|
| Setup | `./share setup lite` | `./share setup full` |
| Database | Embedded SQLite, no separate service | Private single-node CouchDB 3.5.4 |
| Data in a standard install | `data/mindarchy.sqlite3` and its journal files | `data/couchdb/`, including users, catalog and map databases |
| Extra software | None | Docker with [Compose](https://docs.docker.com/compose/install/) supporting `up --wait`, or [your own CouchDB](#use-an-existing-couchdb) |

Run **one Mindarchy Share process per installation**. Use a persistent local disk.
Changing the storage setting does **not** copy accounts, maps or invitations
between engines. Keep the same server URL and storage when upgrading.

## 1. Unpack on your server

Use a regular Linux account with Bash, tar and standard command-line tools.
The package includes the server and maintenance commands. You do not need Qt,
Go, a compiler or the desktop app on the server.

Run `uname -m`. Pick `amd64` for `x86_64` or `arm64` for `aarch64` / `arm64`.
Use the native archive for the server. Running the x86-64 build under
[QEMU user-mode translation](https://go.dev/wiki/MinimumRequirements) on ARM
can cause intermittent crashes.
Copy the matching archive and its `.sha256` file from a trusted source into
your home directory. These x86-64 commands create `~/mindarchy-share`. If that
directory already exists, follow [Upgrades](#backups-restore-and-upgrades).

```sh
cd "$HOME"
sha256sum -c mindarchy-share-linux-amd64.tar.gz.sha256 &&
  tar -xzf mindarchy-share-linux-amd64.tar.gz &&
  cd mindarchy-share
```

Continue only if the checksum says `OK`. On ARM64 substitute `arm64` in both
filenames. Both editions listen on `127.0.0.1:8080` by default.

## 2. Choose one setup

**Lite** creates a private SQLite file, account tables and indexes. Keep
the data directory on the same host as the server. [SQLite WAL](https://sqlite.org/wal.html)
uses sidecar files and requires local filesystem locking.

```sh
./share setup lite
```

**Full** downloads and starts the official [CouchDB image](https://docs.couchdb.org/en/stable/install/docker.html).
Your account needs access to a running Docker engine. The bundled database
also needs port `127.0.0.1:15984` free.

```sh
docker compose version
./share setup full
```

Full generates a random service password and cookie secret. It waits for CouchDB,
[initializes its system databases](https://docs.couchdb.org/en/stable/setup/single-node.html),
creates the private `mindarchy-content` catalog and installs the account indexes.
Only the Go server needs to reach CouchDB. Keep its port private.

Both commands create `server.env` with owner-only permissions. You can repeat the
same command after fixing an interrupted setup. It keeps existing credentials.
The launcher reads literal `MINDARCHY_KEY=value` lines. Use no shell quotes,
`export` or spaces around `=`. Never share this file with desktop users.

## 3. Create accounts and start

Create one account per person, including yourself. Use these commands for either
edition. Each prompts for a new password without echoing it.

```sh
./share add-user alice
./share add-user bob
./share serve
```

Choose a unique, long password for each person and deliver it privately.
Passwords must fit on one line and contain 8–1024 bytes. Account names are
case-sensitive. Start with a letter or digit and use up to 128 ASCII letters,
digits or `.`, `@`, `_`, `+`, `-`. The `acct_` prefix is reserved.
There is no public registration. Keep the CouchDB service account for the server.

The server stays in the foreground. In a second terminal check both endpoints.

```sh
curl -fsS http://127.0.0.1:8080/healthz
curl -fsS http://127.0.0.1:8080/readyz
```

Look for `alive` and `ready`. Readiness checks storage. Press Ctrl+C in the
first terminal to stop gracefully before switching to a background service.
A browser visiting `/` will see 404. This is the desktop API.

## 4. Keep it running

On a systemd host with the package in `~/mindarchy-share`, install the supplied
user service as the same Linux account that ran setup.

```sh
mkdir -p ~/.config/systemd/user
install -m 0644 mindarchy-share.service ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now mindarchy-share.service
systemctl --user status mindarchy-share.service
```

To start at boot and keep the service running after logout, enable
[lingering](https://www.freedesktop.org/software/systemd/man/latest/loginctl.html)
with `sudo loginctl enable-linger "$USER"` if needed. If installed elsewhere,
adjust both paths in the unit. Full also needs Docker running at boot. Its
container uses `restart: unless-stopped`. Use `./share db status`,
`./share db stop` and `./share db start` to manage that container.

## 5. Give collaborators one HTTPS address

For a test on the server itself, use `http://127.0.0.1:8080`. For remote clients,
put a reverse proxy on the same host. Leave Mindarchy on loopback. Do not expose
plain HTTP or the database to the internet. Use a dedicated hostname, such as
`share.example.com`, with no path suffix.

With Caddy installed, point the hostname's DNS records at the server, allow
public TCP ports 80 and 443, and add this site to `/etc/caddy/Caddyfile` using
your real hostname. A copy is in `Caddyfile.example`.

```caddyfile
share.example.com {
    reverse_proxy 127.0.0.1:8080
}
```

Caddy handles [HTTPS](https://caddyserver.com/docs/automatic-https) and
[WebSocket upgrades](https://caddyserver.com/docs/caddyfile/directives/reverse_proxy).
Set `MINDARCHY_SECURE_COOKIES=true` in `server.env` for HTTPS and restart the
service. Use the HTTPS URL for sign-in from then on. The commands below assume
Caddy is already running as a system service.

```sh
sudo caddy validate --config /etc/caddy/Caddyfile
sudo systemctl reload caddy
systemctl --user restart mindarchy-share
curl -fsS https://share.example.com/readyz
```

For another proxy, forward the whole origin, including `/v1/events` and
`/v1/maps/{id}/live`, and allow long-lived WebSockets. Avoid logging credentials,
cookies or invitation URLs. For public access, limit login attempts at the proxy.

## 6. Try sharing in Mindarchy

1. On both devices open **Share → Change server… → Custom address…**. Enter
   `https://share.example.com` with your hostname, then select **Use server**.
   If already signed in, select your account name to change the server.
2. Sign in once as Alice and once as Bob on their respective devices. The first
   successful sign-in makes each username available for invitations.
3. Alice opens a map, enters `bob`, selects **Can edit** or **Can view**, then
   chooses **Share and invite**. Bob opens **Shared maps** and selects **Accept**.
   Pending invitations also arrive on reconnect and expire after seven days.
   **Copy code** allows private delivery to the same recipient.
4. Edit a node as Alice. Bob should see it live. A viewer can follow edits
   without changing the map. An editor can make changes that Alice sees.
   Wait for **Saved**, restart the server and reopen the map to check persistence.

## Accounts and maintenance

Run commands in the installation directory. Use `./share passwd bob` to reset
a password. This keeps the account ID and map access. An attempt to add the same
name twice fails without replacing the original account. For unattended use,
pipe one password line from a secret manager to standard input. Never pass it as
a command-line argument.

For history maintenance, stop Mindarchy Share, leave the database available,
and take a backup first. The inspection command changes no map history.

```sh
./share maintenance -map MAP_ID
./share maintenance -map MAP_ID -action checkpoint -keep 100 -grace 24h -apply
# After the grace period, with Mindarchy Share stopped again
./share maintenance -map MAP_ID -action collect -apply
```

Replace `MAP_ID` with the map's UUID. A checkpoint keeps the recent batches and
schedules older history for collection. Collection retains operation receipts
for offline retries. No cleanup runs automatically.

## Backups, restore and upgrades

For a consistent cold backup, stop the server and keep the private configuration
with **all** data. Use a protected location outside the installation. From
`~/mindarchy-share` with the user service installed, choose the block for your
edition. Only continue past a command if it succeeds.

**Lite** needs no additional service or administrator access.

```sh
umask 077
backup="$HOME/mindarchy-backup-$(date +%Y%m%d-%H%M%S).tar.gz"
systemctl --user stop mindarchy-share &&
  tar -czf "$backup" server.env data &&
  systemctl --user start mindarchy-share
```

**Full** also stops CouchDB. Its container owns files under `data/couchdb/`.

```sh
umask 077
backup="$HOME/mindarchy-backup-$(date +%Y%m%d-%H%M%S).tar.gz"
systemctl --user stop mindarchy-share &&
  ./share db stop &&
  sudo tar -czf - server.env data > "$backup" &&
  ./share db start &&
  systemctl --user start mindarchy-share
```

If backup fails, resolve the error and restart any stopped services.
Check that the archive can be listed with `tar -tzf "$backup"`, encrypt
off-host copies and test a restore. Copying one live SQLite file can miss the
journal. Copying just the CouchDB catalog omits the maps and users.

**Restore** into a fresh matching package with both services stopped. Extract the
backup there as the original account for Lite or with `sudo tar -xzf BACKUP`
for Full, preserving ownership. Check `server.env` is readable only by the
service account. Start CouchDB for Full, then start the server. Verify
`/readyz`, sign in and open a known map. Never run two writers against the same
data.

**Upgrade** after a backup. Check the new checksum, unpack into a separate
directory and stop the old server. Replace the packaged files in the original
directory, keeping `server.env` and `data/`. For Full, review CouchDB release
notes before changing image versions, then run `./share db start`. If the unit
changed, reinstall it and reload systemd. Restart Mindarchy Share, check readiness
and open a saved map. Retain the old package and its matching backup for rollback.

## Use an existing CouchDB

Skip `setup full` when you already run private CouchDB. In a fresh package,
create `server.env` with `umask 077; touch server.env`, then edit it. Use your
actual URL, catalog and credentials. Use HTTPS for a database on another host.

```ini
MINDARCHY_STORAGE=couchdb
MINDARCHY_LISTEN_ADDR=127.0.0.1:8080
MINDARCHY_SECURE_COOKIES=false
MINDARCHY_COUCHDB_URL=http://127.0.0.1:5984
MINDARCHY_COUCHDB_DATABASE=mindarchy-content
MINDARCHY_COUCHDB_USER=mindarchy_service
MINDARCHY_COUCHDB_PASSWORD=replace-with-your-existing-secret
```

Use a dedicated instance. The service needs permission to create databases,
set database security and install design documents. Account commands also
manage CouchDB's shared `_users` database. For a new catalog, run `./share init`
once. On an existing Mindarchy server, keep the original catalog and users.
Back up all databases and stop the old writer before starting this one.
Existing catalog permissions are preserved. Restrict direct access to
administrators. Existing maps remain in place. New maps get their own database.
Use your database operator's backup procedure for this option.

## Troubleshooting

| Symptom | What to check |
|---|---|
| Server will not start | Run `journalctl --user -u mindarchy-share -n 50`. Check the listen port, directory ownership and free disk space. |
| Full setup stopped early | Check `docker compose version`, Docker permissions, port 15984 and `./share db status`. Fix the cause and repeat `./share setup full`. |
| Sign-in works but requests fail | Use the HTTPS hostname when secure cookies are on. Check `/readyz` and that the proxy forwards cookies. |
| An invitee cannot be found | Check username spelling and that the person signed in to this exact server at least once. |
| Live edits or invitations stall | Check WebSocket forwarding, proxy timeouts and that just one server process owns the data. |
