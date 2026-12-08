#!/bin/bash
set -euo pipefail

marker=$(mktemp /tmp/bankai-host-only.XXXXXXXX)
trap 'rm -f -- "$marker"' EXIT
host=$(hostname)

"$1" <<EOF_INNER
set -e
test "\$(hostname)" = "bankai-test"
test "\$\$" -eq 1
test "\$(cat /proc/1/comm)" = "sh"
test "\$(pwd)" = /
test ! -e "$marker"
test ! -e /snap
test ! -e /home
test -c /dev/null
test "\$(id -u)" -eq 0
test "\$(id -g)" -eq 0
grep -q 'lo:' /proc/net/dev
test -x /bin/busybox
echo "All namespace tests passed"
exit 0
EOF_INNER

test "$(hostname)" = "$host"
test -f "$marker"
