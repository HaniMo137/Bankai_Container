#!/usr/bin/env bash
set -euo pipefail

# Create a host-only file to verify that the old root is no longer visible.
marker=$(mktemp /tmp/bankai-host-only.XXXXXXXX)
trap 'rm -f -- "$marker"' EXIT
host=$(hostname)

"$1" "$2" <<EOF_INNER
set -e
test "\$(hostname)" = "bankai-test"
test "\$\$" -eq 1
test "\$(cat /proc/1/comm)" = "sh"
test -f /etc/alpine-release
grep -q '^ID=alpine$' /etc/os-release
test "\$(pwd)" = "/"
test ! -e "$marker"
test -c /dev/null
test "\$(id -u)" -eq 0
test "\$(id -g)" -eq 0
grep -q 'lo:' /proc/net/dev
echo "Alpine rootfs tests passed"
exit 0
EOF_INNER

test "$(hostname)" = "$host"
test -f "$marker"
