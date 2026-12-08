#!/usr/bin/env python3
"""Exercise the real launcher. No fake cgroups, no pretend baby processes."""

import argparse
import os
from pathlib import Path
import select
import signal
import subprocess
import time
import uuid


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def test_cli(binary, expected_version=None):
    if expected_version is not None:
        result = subprocess.run([binary, "--version"], capture_output=True, text=True, timeout=5)
        require(result.returncode == 0 and result.stdout.strip() == f"Bankai {expected_version}"
                and not result.stderr, "Incorrect --version output")
        print("PASS: CLI reports the configured version")

    # All of these must be rejected before touching cgroups or spawning children.
    for arguments, diagnostic in [
        ([], "Usage:"),
        (["demo", "50"], "Usage:"),
        (["demo", "50", "25", "/tmp", "extra"], "Usage:"),
        (["", "50", "25"], "Invalid container name"),
        (["../escape", "50", "25"], "Invalid container name"),
        (["hello world", "50", "25"], "Invalid container name"),
        *[(["demo", value, "25"], "Invalid memory limit")
          for value in ("0", "-1", "50x", "", "2147483648", " 50")],
        *[(["demo", "50", value], "Invalid CPU percentage")
          for value in ("0", "-1", "101", "25.5", "", "2147483648")],
    ]:
        result = subprocess.run([binary, *arguments], capture_output=True, text=True, timeout=5)
        require(result.returncode == 1, f"CLI accepted {arguments!r}")
        require(diagnostic in result.stderr, f"Missing diagnostic for {arguments!r}")
    print("PASS: CLI rejects invalid arguments")


def new_group():
    name = "bankai-test-" + uuid.uuid4().hex[:12]
    return name, Path("/sys/fs/cgroup") / ("bankai_" + name)


def wait_for_ready(process):
    # Read bytes directly so Python buffering cannot hide an already-read marker
    # from select(). This deadline also catches a child stuck on its release pipe.
    output = b""
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        readable, _, _ = select.select([process.stdout], [], [], max(0, deadline - time.monotonic()))
        if not readable:
            break
        chunk = os.read(process.stdout.fileno(), 4096)
        if not chunk:
            break
        output += chunk
        if b"BANKAI_READY\n" in output:
            return
    raise AssertionError("Container never became ready:\n" + output.decode(errors="replace"))


def cleanup_session(process, group):
    # If an assertion fails, kill our private process group before attempting
    # removal. Never recursively remove kernel-provided cgroup files.
    if group.exists() or process.poll() is None:
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
    process.wait(timeout=5)
    for stream in (process.stdin, process.stdout, process.stderr):
        if stream is not None:
            stream.close()
    if group.exists():
        deadline = time.monotonic() + 2
        while True:
            try:
                group.rmdir()
                break
            except OSError:
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.05)


def test_running_container(binary, rootfs, expected, kill_child=False, test_oom=False):
    name, group = new_group()
    command = [binary, name, "64", "100" if test_oom else "25"] + ([rootfs] if rootfs else [])
    # The first workload checks cgroup membership, before reporting readiness.
    # Put printf/read/exit on one line so the shell parses the whole line before
    # read consumes the exit-code input we send later.
    script = f'''set -e
test "$(hostname)" = "{name}"
test "$$" -eq 1
case "$(cat /proc/self/cgroup)" in
    0::*/bankai_{name}) ;;
    *) exit 91 ;;
esac
'''
    script += 'test "$(pwd)" = /\n'
    script += """test "$(id -u)" -eq 0
test "$(id -g)" -eq 0
test "$(awk 'NR > 2 { sub(/:$/, "", $1); print $1 }' /proc/net/dev)" = lo
ip link show lo | grep -Eq '[<,]UP[,>]'
routes=$(ip route)
test -z "$routes"
touch /tmp/bankai-identity-test
rm /tmp/bankai-identity-test
"""
    if rootfs:
        script += 'test -f /etc/alpine-release\n'
    else:
        script += 'test ! -e /snap\ntest ! -e /home\ntest -x /bin/busybox\n'
    if test_oom:
        # BusyBox awk allocates and touches real memory, without Python or swap.
        script += """awk 'BEGIN { for (i=0;i<1000;i++) a[i]=i }'
if awk 'BEGIN { for (i=0;i<2000000;i++) a[i]=i }'; then
    exit 92
else
    test "$?" -eq 137
fi
"""
    script += 'printf "BANKAI_READY\\n"; IFS= read -r result; exit "$result"\n'

    process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, start_new_session=True, bufsize=0)
    try:
        process.stdin.write(script.encode())
        wait_for_ready(process)
        require(group.joinpath("memory.max").read_text().strip() == "67108864",
                "Incorrect memory limit")
        require(group.joinpath("memory.swap.max").read_text().strip() == "0",
                "Swap must be disabled")
        cpu_limit = "100000 100000" if test_oom else "25000 100000"
        require(group.joinpath("cpu.max").read_text().strip() == cpu_limit,
                "Incorrect CPU limit")
        if test_oom:
            events = dict(line.split() for line in group.joinpath("memory.events").read_text().splitlines())
            require(int(events["oom_kill"]) > 0, "No cgroup OOM kill recorded")
        members = group.joinpath("cgroup.procs").read_text().split()
        require(len(members) == 1, f"Expected the shell's host PID, found {members}")
        host_pid = int(members[0])
        require(host_pid != process.pid, "Launcher itself was attached to the container cgroup")
        child_proc = Path("/proc") / str(host_pid)
        for namespace in ("user", "net"):
            require(os.readlink(child_proc / "ns" / namespace) !=
                    os.readlink(Path("/proc/self/ns") / namespace),
                    f"Container shares host {namespace} namespace")
        for mapping in ("uid_map", "gid_map"):
            require((child_proc / mapping).read_text().split() == ["0", "65534", "1"],
                    f"Incorrect {mapping}")
        status = dict(line.split(":", 1) for line in (child_proc / "status").read_text().splitlines()
                      if ":" in line)
        for field in ("Uid", "Gid"):
            require(status[field].split() == ["65534"] * 4,
                    f"Container has unexpected host {field}")
        require(not status["Groups"].strip(), "Host supplementary groups leaked")
        require(status["NoNewPrivs"].strip() == "1", "no_new_privs was not set")
        if kill_child:
            # Send from the host: PID 1 has special signal rules inside its namespace.
            os.kill(host_pid, signal.SIGKILL)
        else:
            process.stdin.write(f"{expected}\n".encode())
        process.stdin.close()
        actual = process.wait(timeout=10)
        require(actual == expected, f"Expected exit {expected}, got {actual}")
        require(not group.exists(), "Launcher left its cgroup behind")
    finally:
        cleanup_session(process, group)
    mode = "Alpine" if rootfs else "minimal rootfs"
    print(f"PASS: {mode}, namespace/cgroup membership, isolated identity/network, resource limits, exit {expected}, cleanup")
    if test_oom:
        print("PASS: memory-intensive process killed, shell survived, OOM event recorded")


def test_startup_failures(binary):
    name, group = new_group()
    process = subprocess.Popen([binary, name, "64", "25", "/bankai-missing-" + uuid.uuid4().hex],
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, text=True, start_new_session=True)
    try:
        _, errors = process.communicate(input="", timeout=10)
        require(process.returncode == 1 and "Invalid rootfs:" in errors,
                f"Expected rootfs setup failure: {errors}")
        require(not group.exists(), "Failed rootfs setup leaked a cgroup")
    finally:
        cleanup_session(process, group)

    name, group = new_group()
    group.mkdir()
    process = None
    try:
        process = subprocess.Popen([binary, name, "64", "25"], stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                   text=True, start_new_session=True)
        output, errors = process.communicate(input="echo WORKLOAD_STARTED\nexit\n", timeout=10)
        require(process.returncode == 1 and "File exists" in errors,
                "Existing cgroup was not rejected")
        require("WORKLOAD_STARTED" not in output, "Rejected launch ran its workload")
        require(group.is_dir(), "Rejected launch deleted a cgroup it did not own")
    finally:
        if process is not None:
            cleanup_session(process, group)
        elif group.exists():
            group.rmdir()
    print("PASS: rootfs failure cleanup and existing-cgroup rejection")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("binary")
    parser.add_argument("--integration", action="store_true")
    parser.add_argument("--rootfs")
    parser.add_argument("--expected-version")
    args = parser.parse_args()
    binary = str(Path(args.binary).resolve())
    test_cli(binary, args.expected_version)
    if args.integration:
        require(os.geteuid() == 0, "Integration tests require root and writable cgroup v2")
        for rootfs in [None] + ([str(Path(args.rootfs).resolve())] if args.rootfs else []):
            test_running_container(binary, rootfs, 0)
            test_running_container(binary, rootfs, 7)
            test_running_container(binary, rootfs, 137, kill_child=True)
        test_running_container(binary, None, 0, test_oom=True)
        test_startup_failures(binary)


if __name__ == "__main__":
    main()
