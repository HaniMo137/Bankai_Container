#!/usr/bin/env bash
set -euo pipefail

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
build="$repo/build"
prefix=/usr/local
jobs=2
integration=false

usage() {
    cat <<'EOF'
Usage: bash scripts/install_bankai.sh [options]

Configure, build, test, then install Bankai and its BusyBox dependency.
Run as your normal user; sudo is used only when needed.

  --prefix PATH      Install under this absolute path (default: /usr/local)
  --build-dir PATH   CMake build directory (default: repository/build)
  --jobs N           Parallel build jobs (default: 2)
  --integration      Also run root-only namespace and cgroup tests before install
  -h, --help         Show this help
EOF
}

die() { echo "Error: $*" >&2; exit 1; }

while (($#)); do
    case "$1" in
        --prefix|--build-dir|--jobs)
            (($# >= 2)) || die "$1 needs a value"
            case "$1" in
                --prefix) prefix=$2 ;;
                --build-dir) build=$2 ;;
                --jobs) jobs=$2 ;;
            esac
            shift 2
            ;;
        --integration) integration=true; shift ;;
        -h|--help) usage; exit 0 ;;
        *) die "Unknown option: $1 (see --help)" ;;
    esac
done

[[ $(uname -s) == Linux ]] || die "Bankai needs Linux"
[[ $prefix == /* ]] || die "--prefix must be an absolute path"
[[ -n $build ]] || die "--build-dir cannot be empty"
[[ $jobs =~ ^[1-9][0-9]*$ ]] || die "--jobs must be a positive integer"
for tool in cmake ctest c++ make dpkg-deb python3 install ln realpath; do
    command -v "$tool" >/dev/null || die "Missing prerequisite: $tool (see README.md)"
done

prefix=$(realpath -m -- "$prefix")
build=$(realpath -m -- "$build")
runtime="$prefix/libexec/bankai"
command_path="$prefix/bin/bankai"

# /proc/self/exe follows this link, so BusyBox stays beside the real executable.
link_target=../libexec/bankai/bankai
if [[ -e $command_path || -L $command_path ]]; then
    [[ -L $command_path && $(readlink -- "$command_path") == "$link_target" ]] ||
        die "$command_path already exists and is not our installation link"
fi
for directory in "$prefix/bin" "$prefix/libexec" "$runtime" "$runtime/dependencies"; do
    [[ ! -L $directory ]] || die "Refusing symlink installation directory: $directory"
done

echo '== Configure and build =='
cmake -S "$repo" -B "$build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --parallel "$jobs"

for artifact in bankai dependencies/busybox dependencies/copyright; do
    [[ -f $build/$artifact ]] || die "Missing build artifact: $build/$artifact"
done

echo '== Unprivileged tests =='
ctest --test-dir "$build" \
    -R '^(cgroup_lifecycle_test|cgroup_resources_test|launcher_cli_test)$' \
    --output-on-failure

as_root=()
if $integration && ((EUID != 0)); then
    command -v sudo >/dev/null || die "--integration requires sudo or root"
    as_root=(sudo)
fi
if $integration; then
    echo '== Privileged integration tests =='
    "${as_root[@]}" ctest --test-dir "$build" --output-on-failure
    "${as_root[@]}" "$build/cgroup_lifecycle_test" --cgroup-parent /sys/fs/cgroup
    "${as_root[@]}" "$build/cgroup_resources_test" --cgroup-parent /sys/fs/cgroup
fi

# Ask for elevation only after the build and tests have earned their dinner.
installer=()
ancestor=$prefix
while [[ ! -e $ancestor ]]; do ancestor=$(dirname -- "$ancestor"); done
if ((EUID != 0)) && [[ ! -w $ancestor ]]; then
    command -v sudo >/dev/null || die "Installation at $prefix requires sudo or a writable --prefix"
    installer=(sudo)
fi
for directory in "$prefix/bin" "$prefix/libexec" "$runtime" "$runtime/dependencies"; do
    if ((EUID != 0)) && [[ -d $directory && ! -w $directory ]]; then
        command -v sudo >/dev/null || die "Installation at $directory requires sudo"
        installer=(sudo)
    fi
done

echo "== Install into $prefix =="
"${installer[@]}" install -d -m 0755 -- "$prefix/bin" "$runtime/dependencies"
"${installer[@]}" install -m 0755 -- "$build/bankai" "$runtime/bankai"
"${installer[@]}" install -m 0755 -- "$build/dependencies/busybox" "$runtime/dependencies/busybox"
"${installer[@]}" install -m 0644 -- "$build/dependencies/copyright" "$runtime/dependencies/copyright"
# Publish the command after all runtime files have arrived.
"${installer[@]}" ln -sfnT -- "$link_target" "$command_path"

echo "Installed: $command_path"
echo 'Run: sudo bankai demo 64 25'
case ":$PATH:" in
    *":$prefix/bin:"*) ;;
    *) echo "Add $prefix/bin to your shell's PATH to use the bankai command." ;;
esac
