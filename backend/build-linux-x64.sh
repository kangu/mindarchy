#!/usr/bin/env bash
# Cross-build portable Linux x86_64 binaries with Go alone.
set -euo pipefail

backend_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_dir="$(cd -- "$backend_dir/.." && pwd)"
output_dir="${MINDARCHY_LINUX_OUTPUT_DIR:-$repo_dir/dist/linux-x64}"
if [[ "$output_dir" != /* ]]; then output_dir="$repo_dir/$output_dir"; fi
mkdir -p -- "$output_dir"

command -v go >/dev/null 2>&1 || { echo 'Go is required (see backend/go.mod for the version).' >&2; exit 1; }

staging_dir="$(mktemp -d "$output_dir/.build.XXXXXX")"
trap 'rm -rf -- "$staging_dir"' EXIT

printf 'Building Linux x64 backend with %s\n' "$(go version)"
cd "$backend_dir"
export GOOS=linux GOARCH=amd64 CGO_ENABLED=0
go build -trimpath -ldflags='-s -w' -o "$staging_dir/mindarchy-server" ./cmd/mindarchy-server
go build -trimpath -ldflags='-s -w' -o "$staging_dir/mindarchy-maintenance" ./cmd/mindarchy-maintenance

mv -f -- "$staging_dir/mindarchy-server" "$output_dir/mindarchy-server"
mv -f -- "$staging_dir/mindarchy-maintenance" "$output_dir/mindarchy-maintenance"
printf 'Linux x64 binaries ready:\n  %s/mindarchy-server\n  %s/mindarchy-maintenance\n' "$output_dir" "$output_dir"
