#!/usr/bin/env bash
# Build the backend for Linux x86_64. On Linux, uses the native C toolchain;
# on macOS, uses Zig as a CGO cross-compiler for the Automerge dependency.
set -euo pipefail

backend_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_dir="$(cd -- "$backend_dir/.." && pwd)"
output_dir="${MINDARCHY_LINUX_OUTPUT_DIR:-$repo_dir/dist/linux-x64}"
if [[ "$output_dir" != /* ]]; then output_dir="$repo_dir/$output_dir"; fi
mkdir -p -- "$output_dir"

command -v go >/dev/null 2>&1 || { echo 'Go is required (see backend/go.mod for the version).' >&2; exit 1; }

staging_dir="$(mktemp -d "$output_dir/.build.XXXXXX")"
trap 'rm -rf -- "$staging_dir"' EXIT

host_os="$(uname -s)"
host_arch="$(uname -m)"
extra_ldflags=""
if [[ -n "${MINDARCHY_LINUX_CC:-}" ]]; then
    cc_command="$MINDARCHY_LINUX_CC"
elif [[ "$host_os" == Linux && ( "$host_arch" == x86_64 || "$host_arch" == amd64 ) ]]; then
    cc_command="$(command -v cc || command -v gcc || true)"
    [[ -n "$cc_command" ]] || { echo 'A C compiler is required for the CGO Automerge dependency.' >&2; exit 1; }
elif command -v zig >/dev/null 2>&1; then
    zig_command="$(command -v zig)"
    cc_command="$staging_dir/linux-x64-cc"
    cat > "$cc_command" <<EOF
#!/usr/bin/env sh
exec "$zig_command" cc -target x86_64-linux-gnu "\$@"
EOF
    chmod +x "$cc_command"
    # The pinned Automerge Rust archive uses GCC's unwinder symbols.
    extra_ldflags='-lunwind'
else
    echo 'Cross-building Linux x64 from this host needs Zig (`brew install zig`) or MINDARCHY_LINUX_CC pointing to a Linux x64 cross-compiler.' >&2
    exit 1
fi

printf 'Building Linux x64 backend with Go %s and CGO compiler %s\n' "$(go version | awk '{print $3}')" "$cc_command"
cd "$backend_dir"
export GOOS=linux GOARCH=amd64 CGO_ENABLED=1 CC="$cc_command"
if [[ -n "$extra_ldflags" ]]; then
    export CGO_LDFLAGS="${CGO_LDFLAGS:+$CGO_LDFLAGS }$extra_ldflags"
fi
go build -trimpath -ldflags='-s -w' -o "$staging_dir/mindarchy-server" ./cmd/mindarchy-server
go build -trimpath -ldflags='-s -w' -o "$staging_dir/mindarchy-maintenance" ./cmd/mindarchy-maintenance

mv -f -- "$staging_dir/mindarchy-server" "$output_dir/mindarchy-server"
mv -f -- "$staging_dir/mindarchy-maintenance" "$output_dir/mindarchy-maintenance"
printf 'Linux x64 binaries ready:\n  %s/mindarchy-server\n  %s/mindarchy-maintenance\n' "$output_dir" "$output_dir"
