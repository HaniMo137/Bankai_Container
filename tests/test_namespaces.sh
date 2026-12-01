#!/bin/bash
set -e

"$1" <<'EOF'
set -e
test "$(hostname)" = "bankai-test"
test "$$" -eq 1
test "$(cat /proc/1/comm)" = "bash"
echo "All namespace tests passed"
exit 0
EOF
