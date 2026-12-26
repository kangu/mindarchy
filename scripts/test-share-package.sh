#!/usr/bin/env bash
# Offline smoke test of a trusted release archive. Never start a container or
# connect to an existing installation, even when Docker is available.
set -euo pipefail
umask 077
[[ $# == 1 ]] || { echo 'Usage: test-share-package.sh PATH_TO_NATIVE_ARCHIVE' >&2; exit 2; }
archive="$(realpath -- "$1")"
(cd "$(dirname -- "$archive")" && sha256sum --check "$(basename -- "$archive").sha256")
scratch="$(realpath -- "$(mktemp -d)")"
trap 'rm -rf -- "$scratch"' EXIT
# Verify that the launcher protects new settings and data even on hosts with
# permissive defaults. The temporary root itself stays private.
umask 022

# Simulate a host without Docker, including an interrupted Full setup.
mkdir "$scratch/bin"
printf '#!/bin/sh\nexit 1\n' > "$scratch/bin/docker"
chmod 700 "$scratch/bin/docker"
export PATH="$scratch/bin:$PATH"
expect_failure() {
    local message=$1
    shift
    if timeout 20 "$@" > "$scratch/diagnostic" 2>&1 || ! grep -Fq "$message" "$scratch/diagnostic"; then
        cat "$scratch/diagnostic" >&2
        echo "Expected failure containing '$message'" >&2
        exit 1
    fi
}

for edition in lite full; do
    mkdir "$scratch/$edition"
    tar -xzf "$archive" -C "$scratch/$edition"
    cd "$scratch/$edition/mindarchy-share"
    for file in README.md BUILD.txt compose.yaml Caddyfile.example mindarchy-share.service LICENSE.md licenses/Go-LICENSE; do
        test -s "$file"
    done
    [[ -x share && -x mindarchy-server && ! -e server.env && ! -e data && ! -e .env ]]
    expect_failure 'Run ./share setup' ./share serve
    if [[ "$edition" == lite ]]; then
        # A failed atomic publish must not leave a temporary settings file.
        cp "$scratch/bin/docker" "$scratch/bin/ln"
        expect_failure 'Could not save server.env' ./share setup lite
        rm -- "$scratch/bin/ln"
        if compgen -G 'server.env*' >/dev/null; then exit 1; fi
        ./share setup lite
        cp server.env "$scratch/original"
        ./share setup lite
        expect_failure 'already selects another backend' ./share setup full
        cmp "$scratch/original" server.env
        [[ $(stat -c %a data/mindarchy.sqlite3) == 600 ]]
        printf 'example-password\n' | ./share add-user alice
        printf 'other-password\n' | expect_failure 'user already exists' ./share add-user alice
        printf 'new-password\n' | ./share passwd alice
        mv data/mindarchy.sqlite3 "$scratch/db"
        expect_failure 'SQLite database missing' ./share serve
        [[ ! -e data/mindarchy.sqlite3 ]]
        mv "$scratch/db" data/mindarchy.sqlite3
    else
        expect_failure 'requires Docker' ./share setup full
        cp server.env "$scratch/original"
        expect_failure 'requires Docker' ./share setup full
        expect_failure 'already selects another backend' ./share setup lite
        cmp "$scratch/original" server.env
        grep -Eq '^MINDARCHY_COUCHDB_PASSWORD=[0-9a-f]{64}$' server.env
        grep -Eq '^MINDARCHY_COUCHDB_SECRET=[0-9a-f]{64}$' server.env
        grep -Eq '^MINDARCHY_COMPOSE_PROJECT=mindarchy-share-[0-9a-f]{16}$' server.env
        mkdir -p data/couchdb
    fi
    [[ $(stat -c %a server.env) == 600 ]]
    mv server.env "$scratch/saved-$edition"
    expect_failure 'Found existing data' ./share setup "$edition"
    [[ ! -e server.env ]]
done
echo 'Standalone package checks passed.'
