# Run the Mindarchy backend with systemd

This guide installs the Go collaboration server as a system service on a
systemd-based Linux host. CouchDB can remain a separate bare-metal service; the
Mindarchy process connects to it over HTTP. The example listens on port 8080 and
uses a dedicated, unprivileged `mindarchy` account.

## 1. Build or transfer the Linux binary

From the repository root on the Mac, the cross-build script creates Linux x64
binaries in `dist/linux-x64/`:

```sh
./backend/build-linux-x64.sh
scp dist/linux-x64/mindarchy-server user@SERVER:/tmp/mindarchy-server
```

Or build directly on the Linux host by running `backend/build.sh` from a Linux
checkout. The server is CGO-linked to the Automerge library, so install a C
compiler on the build host. Copy only `mindarchy-server` to the production host;
the maintenance executable is optional and is not started by this service.

## 2. Install the service account and binary

On the Linux server:

```sh
sudo useradd --system --user-group --home-dir /var/lib/mindarchy --create-home \
  --shell /usr/sbin/nologin mindarchy
sudo install -d -o root -g root -m 0755 /opt/mindarchy/bin
sudo install -o root -g root -m 0755 /tmp/mindarchy-server \
  /opt/mindarchy/bin/mindarchy-server
```

The executable is root-owned and read-only to the service account. The service
does not need to write application state to disk; current collaboration state is
persisted in CouchDB.

## 3. Configure CouchDB and the listen address

Create a root-owned environment file:

```sh
sudo install -d -o root -g mindarchy -m 0750 /etc/mindarchy
sudo install -o root -g mindarchy -m 0640 /dev/null /etc/mindarchy/server.env
sudoedit /etc/mindarchy/server.env
```

Use plain `KEY=value` lines (no `export` statements):

```ini
MINDARCHY_COUCHDB_URL=http://127.0.0.1:5984
MINDARCHY_COUCHDB_DATABASE=mindarchy-content
MINDARCHY_COUCHDB_USER=service-account
MINDARCHY_COUCHDB_PASSWORD=replace-with-a-long-secret
MINDARCHY_LISTEN_ADDR=0.0.0.0:8080
```

Set the database and credentials to the existing CouchDB catalog and service
account. For per-map storage, that CouchDB account also needs privileges to
create databases and configure database security. Keep the environment file
readable only by root and the service group.

For a tailnet-only service, bind `MINDARCHY_LISTEN_ADDR` to the host's Tailscale
IPv4 address and port 8080 instead of `0.0.0.0:8080`. Alternatively, bind to all
interfaces and restrict the port with the host firewall to the Tailscale
interface. Do not expose the plain HTTP listener directly to the public
internet; use an HTTPS reverse proxy or Tailscale HTTPS for public access.

## 4. Install and start the unit

Copy the repository unit file and enable it:

```sh
sudo install -o root -g root -m 0644 backend/systemd/mindarchy.service \
  /etc/systemd/system/mindarchy.service
sudo systemctl daemon-reload
sudo systemctl enable --now mindarchy.service
```

The process starts after network initialization. If CouchDB is on the same
machine, it does not need a hard systemd dependency: if the database is not
ready during startup, Mindarchy exits and systemd retries it after three seconds.

## 5. Verify startup and connectivity

```sh
sudo systemctl status mindarchy.service
sudo journalctl -u mindarchy.service -n 100 --no-pager
curl --fail http://127.0.0.1:8080/healthz
curl --fail http://127.0.0.1:8080/readyz
```

`/healthz` confirms the process responds. `/readyz` also pings CouchDB, so it
should return HTTP 200 only when the server can reach its configured database.
From another machine, test the server's configured address on port 8080 and
ensure its firewall permits that client.

## 6. Upgrade the backend

Build the new binary, copy it to the host, then replace the executable and
restart the service:

```sh
sudo install -o root -g root -m 0755 /tmp/mindarchy-server \
  /opt/mindarchy/bin/mindarchy-server.new
sudo mv /opt/mindarchy/bin/mindarchy-server.new \
  /opt/mindarchy/bin/mindarchy-server
sudo systemctl restart mindarchy.service
sudo systemctl status mindarchy.service
sudo journalctl -u mindarchy.service -n 100 --no-pager
```

Keep a copy of the previous executable until `/readyz` succeeds. Only one active
Mindarchy server should write to a CouchDB catalog at a time; systemd restarts
the same service process but does not make multi-server room routing safe.

Useful operations:

```sh
sudo systemctl stop mindarchy.service
sudo systemctl start mindarchy.service
sudo systemctl restart mindarchy.service
sudo systemctl disable --now mindarchy.service
sudo journalctl -fu mindarchy.service
```
